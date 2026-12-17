# 《无尽之塔》Steam发布版 - 数据模型与持久化策略设计文档

> 文档定位：技术落地系列第 3 篇。回答“数据存在哪、谁写、怎么写、写坏了怎么恢复”，并给出 TcaplusDB 客户端缺失时的替代方案。
> **硬约束**：`DataLayer/MySQL/schema.sql` 的表结构是 8 个服务共享的契约，本文不修改它；文档与代码都必须向它对齐。

## 一、数据契约基线

### 1.1 schema.sql 是唯一 DDL 真值

仓库中关于数据表存在两套互相冲突的描述：

| 来源 | 表设计 |
| --- | --- |
| `DataLayer/MySQL/schema.sql`（可执行 DDL） | `player_character`、`player_skills`、`player_proficiency`、`player_tower_progress`、`player_resonance`、`season_tasks`、`trade_listings`、`trade_history`、`player_achievements`、`steam_leaderboards`、`player_cloud_saves`、`player_anti_cheat_status`、`violation_records` |
| `Doc/详细设计/《…》角色成长模块详细设计文档`（及“分模块”文档） | `player_level_base`、`player_level_peak`、`player_attribute`（`player_id VARCHAR(64)` 主键，`datetime` 时间列） |

**结论：以 schema.sql 为准，三张“player_level_* / player_attribute”表作废**（它们既不存在于 DDL，也与 `steam_id BIGINT` 主键冲突）。两套模型的字段映射如下，供阅读旧文档时对照：

| 旧文档表.字段 | 现 schema 落点 | 说明 |
| --- | --- | --- |
| `player_level_base.player_id` | `player_character.steam_id` | 主键统一为 SteamID |
| `player_level_base.base_level` | `player_character.base_level` | — |
| `player_level_base.base_exp` | **无对应列** | 经验值以“加多少算多少”的即时结算方式处理；如确需存储累计经验，属 schema 变更，需走变更评审（本文不提出） |
| `player_level_base.heart_core_count` | **无对应列** | 塔之心核应属道具/货币体系（缺口 G1），当前无表 |
| `player_level_peak.peak_level` | `player_character.season_level` | 对应“赛季巅峰等级” |
| `player_level_peak.peak_talent_points` | `player_character.available_points` | 语义需产品确认：该列当前被属性点与天赋点共用 |
| `player_level_peak.talent_allocate_record` | **无对应列** | 天赋分配记录缺失，属 schema 缺口 |
| `player_attribute.remaining_attribute_points` | `player_character.available_points` | — |
| `player_attribute.strength/agility/intelligence/constitution` | `player_character` 同名列 | — |
| `player_attribute.last_allocate_time` | `player_character.last_update_time` | 统一的更新时间戳 |
| 旧文档所有 `datetime create_time/update_time` | 各表 `*_time BIGINT UNSIGNED` | 一律 Unix 秒（UTC） |

`schema.sql` 自身存在的语义缺口（**不修改，仅登记**，需产品/主程决策后另开 DDL 变更）：

| 编号 | 缺口 | 影响 |
| --- | --- | --- |
| D1 | 无道具/货币表（`heart_core_count`、`item_id` 无归属） | 交易、掉落、消耗无法闭环 |
| D2 | 无巅峰天赋分配记录列 | 天赋系统无法持久化 |
| D3 | `available_points` 同时承担“属性点”与“巅峰天赋点” | 语义歧义，代码易错 |
| D4 | `player_skills.proficiency` 与 `player_proficiency.proficiency_level/current_exp` 重复 | 双写不一致风险（本文 3.3 给出权威方） |
| D5 | `trade_listings.status` 无枚举约束 | 各服务自行解释（本文 3.4 统一取值） |
| D6 | 无幂等/流水表 | 幂等只能依赖 Redis（本文 4.4） |

### 1.2 类型与单位约定

| 概念 | schema 类型 | proto 类型 | 约定 |
| --- | --- | --- | --- |
| SteamID | `BIGINT UNSIGNED` | `uint64` | 不转换、不哈希、不截断 |
| 时间 | `BIGINT UNSIGNED` | `uint64` | Unix 秒 UTC；禁止存毫秒（日志可用毫秒） |
| 等级/层数/点数 | `INT UNSIGNED` | `uint32` | 层数从 1 开始，0 表示未开始 |
| 价格/税 | `INT UNSIGNED` | `uint32` | 最小货币单位，禁止浮点 |
| 布尔 | `TINYINT(1)` | `bool` | 0/1 |
| 文本 | `VARCHAR/TEXT/LONGTEXT` | `string` | utf8mb4；云存档 `LONGTEXT` |

字符集：schema 已是 `utf8mb4 / utf8mb4_unicode_ci`，连接建立后必须执行 `SET NAMES utf8mb4`（`DBConnection::Connect` 已调用 `mysql_set_character_set`，保留）。

## 二、表归属矩阵（谁能写）

| 表 | 写入服务（唯一） | 读取服务 | 说明 |
| --- | --- | --- | --- |
| `player_character` | CharacterGrowth | TowerClimb、Season、SkillSystem | 角色快照唯一来源 |
| `player_skills` | SkillSystem | TowerClimb、SkillResonance | — |
| `player_proficiency` | SkillSystem | SkillSystem | 熟练度权威表（见 3.3） |
| `player_tower_progress` | TowerClimb | SkillSystem、Season | — |
| `player_resonance` | SkillResonance | 客户端（经 RPC） | — |
| `season_tasks` | Season | 客户端（经 RPC） | 赛季归档时批量标记 |
| `trade_listings` | Trading | Trading | — |
| `trade_history` | Trading | 运营/客服 | 只追加，不更新 |
| `player_achievements` | Steam | CharacterGrowth（只读判定） | — |
| `steam_leaderboards` | Steam | Season（经 RPC） | 唯一双写风险表，已裁定归 Steam |
| `player_cloud_saves` | Steam | CharacterGrowth（经 RPC 备份） | 云存档副本 |
| `player_anti_cheat_status` | AntiCheat | Trading、TowerClimb、Gateway | — |
| `violation_records` | AntiCheat | 运营后台 | 只追加 |

评审规则：**跨服务直写即视为缺陷**（对应架构文档 R3）。读取允许，但必须只读且不得依赖非本服务的写入时序；有性能诉求时走 Redis 读模型，不直连对方表做 JOIN。

## 三、表级读写约束

### 3.1 通用规则

1. 所有写操作使用**参数化语句**（`mysql_stmt_*`）或至少 `mysql_real_escape_string`。现状 `SteamManager::SyncCloudSave` 直接把 `save_data` 拼进 SQL，属**注入 + 截断双重风险**，必须改。
2. 禁止 `SELECT *`：字段顺序变化会导致解析错位（现有代码已按列名读取，保持）。
3. 单条 SQL 超时 3s；连接池获取超时 1s；失败返回 `ErrorCode::DATABASE_ERROR` 并打 ERROR 日志（含 SQL 模板，不含参数值）。
4. 列表查询一律带 `LIMIT`（默认 100，最大 1000）。

### 3.2 `player_character`

- 主键 `steam_id`；首次访问时 `INSERT ... ON DUPLICATE KEY UPDATE` 建档（`base_level=1`，其余 0，`last_update_time=now`），避免“查不到就报错”。
- 属性分配：单事务内 `UPDATE ... SET available_points = available_points - ?, strength = strength + ?, last_update_time = ? WHERE steam_id = ? AND available_points >= ?`，用 `affected_rows=0` 判定并发/余额不足，**不要先 SELECT 再 UPDATE**。
- `season_level` 为赛季数据，赛季重置时清 0；`base_level` 不清。

### 3.3 `player_skills` 与 `player_proficiency`

两表都含熟练度字段，权威归属如下：

| 字段 | 权威 | 说明 |
| --- | --- | --- |
| `player_proficiency.proficiency_level` / `current_exp` | **权威** | 熟练度唯一写入点 |
| `player_skills.proficiency` | 冗余展示值 | 由 SkillSystem 在同事务内回写，允许短暂不一致；客户端展示以 `player_proficiency` 为准 |

写入顺序：先写 `player_proficiency`，再更新 `player_skills.proficiency`，同一 `DBConnection` 事务内完成。

### 3.4 `trade_listings` / `trade_history`

`status` 取值（代码与文档统一）：

| 值 | 含义 | 迁移 |
| --- | --- | --- |
| `0` | 在售 | 创建时 |
| `1` | 已售出 | 购买成功 |
| `2` | 已撤销 | 卖家撤单 |
| `3` | 已过期 | 定时任务（阶段 2） |

购买流程必须单事务 + 行锁：

```sql
START TRANSACTION;
SELECT price, seller_id, status FROM trade_listings WHERE listing_id = ? FOR UPDATE;
-- status != 0 → ROLLBACK，返回 6001
UPDATE trade_listings SET status = 1 WHERE listing_id = ? AND status = 0;
INSERT INTO trade_history (listing_id, seller_id, buyer_id, item_id, price, trade_time, tax) VALUES (...);
COMMIT;
```

税额公式：`tax = floor(price * rate)`，`rate` 取自配置（默认 5%，上限 10%），**服务端计算**，忽略客户端传入值（契约缺陷 C7）。

### 3.5 `player_tower_progress`

- `current_floor` 只增不减（失败/放弃按玩法文档另行处理，若需回退由玩法侧调用 `SaveProgress` 明确写入）。
- `highest_floor` 单调递增：`UPDATE ... SET highest_floor = GREATEST(highest_floor, ?)`。
- `in_progress` 表示“存在未完成挑战”，用于断点续爬判定；结算成功后置 0。
- `total_play_time` 由客户端上报的时长累加，仅作统计，不可作为发奖依据。

### 3.6 `season_tasks`

- `progress` 与 `completed` 由 Season 维护；`CompleteTask` 以 `completed=0 → 1` 的条件更新实现幂等（`affected_rows=0` 表示已领过，返回成功）。
- 赛季切换：不删历史，`season_id` 隔离；`DELETE FROM season_tasks WHERE season_id = ?` 仅用于误建数据清理，不用于赛季归档。

### 3.7 `violation_records` / `player_anti_cheat_status`

- `violation_records` 只追加；`evidence` 存结构化 JSON 文本（含 action、采样窗口、阈值）。
- `player_anti_cheat_status` 单行/玩家，封禁状态唯一来源；`CheckPlayerStatus` 直接读该表（可加 Redis 缓存 30s）。

## 四、Redis 设计与缓存策略

### 4.1 Key 命名规范

```
et:{env}:{service}:{entity}:{id}[:{field}]
例如：et:prod:cg:player:76561198000000000
```

- `env`：`dev` / `test` / `prod`，由配置 `env` 注入（新增配置项，默认 `dev`）。
- 禁止无前缀 key；禁止在 key 中放时间戳（用 `{yyyyMM}` 分桶可接受，仅限统计类）。
- 序列化统一 JSON（`nlohmann::json`），禁止自定义二进制；字段后缀 `:v1` 留给结构变更。

现有代码使用 `cache:player_character:{id}`、`cache:tower_progress:{id}`，与规范不符。映射（阶段 1 可保留旧 key 跑通，M4 统一）：

| 现有 key | 目标 key | TTL |
| --- | --- | --- |
| `cache:player_character:{id}` | `et:{env}:cg:player:{id}` | 2h |
| `cache:tower_progress:{id}` | `et:{env}:tc:progress:{id}` | 2h |

### 4.2 Key 清单

| 用途 | Key | 类型 | TTL | 说明 |
| --- | --- | --- | --- | --- |
| 角色快照缓存 | `et:{env}:cg:player:{steam_id}` | String(JSON) | 2h | Cache-Aside |
| 技能库缓存 | `et:{env}:ss:skills:{steam_id}` | String(JSON) | 30m | 变更即删 |
| 塔层进度缓存 | `et:{env}:tc:progress:{steam_id}` | String(JSON) | 2h | 变更即删 |
| 共鸣图鉴缓存 | `et:{env}:sr:list:{steam_id}` | String(JSON) | 1h | — |
| 当前赛季 | `et:{env}:season:current` | String(JSON) | 5m | 兜底 5m 过期，避免赛季切换延迟 |
| 爬塔层数榜 | `et:{env}:season:lb:{season_id}:floor` | ZSet | 无（赛季结束删除） | score=最高层，member=steam_id |
| 赛季任务进度 | `et:{env}:season:task:{season_id}:{steam_id}` | Hash | 2h | field=task_id |
| 交易板（按道具） | `et:{env}:trade:board:{item_id}` | ZSet | 5m | score=价格，member=listing_id |
| 交易锁 | `et:{env}:lock:trade:{listing_id}` | String | 3s（PX） | `SET NX PX 3000` |
| 属性/购买幂等键 | `et:{env}:idem:{rpc}:{biz_id}` | String | 24h | 值=响应摘要 |
| 行为窗口计数 | `et:{env}:ac:act:{steam_id}:{epoch_minute}` | String(计数) | 120s | `INCR` + `EXPIRE` |
| 封禁状态缓存 | `et:{env}:ac:status:{steam_id}` | String | 30s | 降低 DB 压力 |

### 4.3 缓存模式

统一 **Cache-Aside + 写后删除**：

```
读：GET key → 命中返回；未命中 → 查 MySQL → SET key(TTL) → 返回
写：MySQL 事务 COMMIT → DEL key（失败的重试 1 次，仍失败只告警）
```

- 禁止“先删缓存再写库”（并发下会回填脏数据）。
- 禁止 `DEL` 失败就回滚业务：缓存最终一致，DB 是权威。
- 防穿透：空结果也缓存 60s（值 `"null"`）；防击穿：单 key 用进程内 `shared_mutex` 串行化回源（不引入 Redis 分布式锁，避免为缓存付出锁成本）。
- 防雪崩：TTL 加 ±10% 随机抖动。

### 4.4 幂等与锁

- 幂等键：写接口进入时 `SET et:{env}:idem:{rpc}:{biz_id} <hash> NX EX 86400`；返回 `OK` 才继续，否则直接返回上次结果或 `FAILED`。
- 分布式锁只用于**跨实例互斥**（交易购买、赛季重置），锁值必须带持有者标识（`instance_id + trace_id`），释放用 Lua 比对后删除，禁止无脑 `DEL`。
- 单实例场景（阶段 1 每服务 1 进程）仍保留锁实现，避免扩容时改代码。

### 4.5 Redis 持久化与容量

`DataLayer/Redis/redis.conf` 现状：`maxmemory 2gb`、`allkeys-lru`、`appendonly no`、RDB 三档快照。

结论：
1. `allkeys-lru` 对缓存合适，但**锁与幂等键也会被淘汰**，会导致重复扣减。阶段 1 起将锁/幂等键放到独立 DB（`db=1`），并把该库策略改为 `volatile-ttl`（有 TTL 才淘汰）。
2. 开启 AOF（`appendonly yes`，`everysec`）用于排行榜与赛季任务这类“丢了要重算”的数据；纯缓存可容忍丢失。
3. 容量估算：1000 CCU × 约 2 KB/人 ≈ 2 MB 热数据，2 GB 上限充足；瓶颈在 key 数量而非体积。

## 五、一致性与持久化时序

| 数据类型 | 一致性要求 | 策略 |
| --- | --- | --- |
| 角色等级/属性、交易、赛季任务 | 强一致（DB 权威） | 单事务写入，提交后再更新缓存 |
| 塔层进度 | 强一致（断点续爬依赖） | 每次 `SaveProgress` 落库；不做延迟批量写 |
| 排行榜、成就、云存档 | 最终一致 | 允许异步/重试，失败可重放 |
| 行为采样/日志 | 弱一致 | 允许丢弃，按窗口聚合 |

**对旧文档“每 5 分钟把 Redis 同步回 MySQL”的修正**：该方案在服务端不可取（Redis 故障会丢 5 分钟写、进程重启会丢内存态）。正确做法是“写路径同步落库，Redis 只做读加速”。文档中“定时同步”仅保留给“离线模式本地存档联网补传”这一客户端场景。

## 六、TcaplusDB 缺失的替代方案

### 6.1 现状

- `service_config.json` 中 Season / Trading / AntiCheat 声明依赖 `TcaplusDB`，并配置了 `endpoint/access_key/secret_key`（占位值）。
- 仓库不存在 `DataLayer/TcaplusDB/` 目录，无 SDK、无表定义、无客户端封装；`Server/Common` 中也没有任何 Tcaplus 代码。
- 概要设计与若干详细设计把“赛季归档、交易日志、玩家行为日志、聊天消息 7 天”都寄存在 TcaplusDB 上。

结论：**TcaplusDB 目前是纸面依赖，且是阶段 1 无法满足的依赖**（无客户端、需公网、与容器化/私有化部署冲突）。

### 6.2 替代方案对比

| 方案 | 写入能力 | 查询能力 | 运维成本 | 与现有契约冲突 | 结论 |
| --- | --- | --- | --- | --- | --- |
| A. 复用现有 MySQL 表 + JSONL 归档文件 | 中 | 弱（只能按主键/时间扫） | 低 | 无（不改 schema） | **阶段 1 采用** |
| B. MySQL 按月分表（`*_yyyyMM`） | 中 | 中 | 中 | 需新增表（不在 schema.sql 内） | 阶段 2 候选 |
| C. ClickHouse 自建 | 高 | 强（聚合查询） | 中高 | 无（独立存储） | 阶段 3 推荐 |
| D. 保留 TcaplusDB | 高 | 强 | 高（采购 + 专线 + SDK） | 需补客户端 | 不推荐 |
| E. 什么都不做（只留日志） | — | 无 | 极低 | 无 | 仅用于阶段 1 兜底 |

**决策**：

- 阶段 1：方案 A。交易流水写 `trade_history`（已存在，强一致、可查纠纷）；违规写 `violation_records`；赛季数据用 `season_tasks` + `player_character.season_level`；额外输出 **JSONL 归档日志**（`{log_dir}/archive/{service}/{yyyy-MM-dd}.jsonl`，按天轮转、保留 30 天）用于事后分析。
- 阶段 2：若单表 > 500 万行或需要多维统计，迁移到方案 C（ClickHouse），保留方案 A 的写入接口不变。
- 长期：**不采购 TcaplusDB**。理由：供应商锁定、需公网/专线、无社区版、与 Linux 容器化部署冲突、当前数据量（1000 CCU）用 MySQL/ClickHouse 完全覆盖。
- 动作项：从 `service_config.json` 的 `dependencies` 中移除 `TcaplusDB`，删除 `tcaplusdb` 配置块（保留注释说明历史原因），避免新人误以为需要申请资源。**该改动属配置变更，在阶段 1 M0 执行**。

### 6.3 归档接口抽象（避免以后二次改造）

在 `Server/Common` 增加薄接口，阶段 1 只实现文件与 MySQL 两种：

```cpp
// Common/include/IArchiveWriter.h
class IArchiveWriter
{
public:
    virtual ~IArchiveWriter() = default;
    // category: "trade" | "violation" | "season" | "chat"
    virtual bool Append(const std::string& category, const std::string& json_line) = 0;
};

// 阶段 1：JsonlArchiveWriter（按天轮转）
// 阶段 3：ClickHouseArchiveWriter（批量 INSERT）
```

调用点只依赖 `IArchiveWriter`，切换实现不改业务代码。写失败**不得**影响主流程（记 WARN，计数上报）。

### 6.4 各数据类别的落点

| 数据 | 阶段 1 落点 | 保留 | 阶段 3 |
| --- | --- | --- | --- |
| 交易流水 | `trade_history` + `archive/trade/*.jsonl` | 永久 / 30 天 | ClickHouse `trade_log` |
| 违规记录 | `violation_records` + `archive/violation/*.jsonl` | 永久 | ClickHouse |
| 赛季快照 | `archive/season/{season_id}.jsonl`（重置前导出） | 30 天 | 对象存储 + ClickHouse |
| 行为采样 | 只写日志，不入库 | 7 天 | ClickHouse（采样率可调） |
| 聊天消息 | **不实现**（无社交服务，缺口 G1/社交立项） | — | 立项后定 |

## 七、备份、恢复与容量

| 项 | 方案 |
| --- | --- |
| 全量备份 | 每日 03:00 `mysqldump --single-transaction --routines`，压缩加密后保留 30 天 |
| 增量 | 开启 binlog（`ROW`），保留 7 天，用于 PITR |
| RPO | ≤ 5 分钟（binlog 实时） |
| RTO | ≤ 1 小时（全量 + binlog 重放） |
| Redis | 开启 AOF everysec；排行榜可重建（由 `player_tower_progress` 重算） |
| 恢复演练 | 每季度一次，恢复到独立实例并跑冒烟脚本 |
| 容量预估 | 1000 CCU：`player_*` 表 ≤ 10 万行/年；`trade_history` 月增约 10 万行；单库 < 5 GB，无需分库 |

## 八、数据安全

1. **传输**：客户端 ↔ 服务端阶段 1 明文（仅内网），阶段 2 上 TLS；服务 ↔ MySQL/Redis 在跨机部署时启用 TLS。
2. **存储**：`player_cloud_saves.save_data` 使用 AES-256-GCM 加密后入库，密钥来自环境变量 `ET_CLOUD_SAVE_KEY`（不入库、不入 Git）；加密失败拒绝写入（不能存明文）。
3. **日志脱敏**：禁止打印 `save_data`、session token、数据库口令；`steam_id` 可打印（内部标识）。
4. **最小权限**：8 个服务共用一个数据库账号不符合最小权限原则；阶段 2 按服务拆账号（`cg_app`、`trade_app`…），只授予本服务表的读写权限。阶段 1 允许单账号，但 SQL 中必须只访问归属表。
5. **审计**：封禁/解封、道具补发、赛季重置必须写 `violation_records` 或归档日志，保留操作者标识。

## 九、初始化与种子数据

```bash
# 建库建表（唯一 DDL 入口）
mysql -h 127.0.0.1 -u root -p < DataLayer/MySQL/schema.sql

# 校验
mysql -h 127.0.0.1 -u root -p endless_tower -e "SHOW TABLES;"
```

- 静态配置（技能、共鸣、塔层参数）**不入库**，以 JSON 配置放在 `Server/Config/`（阶段 1 可直接硬编码在 Manager 中，但必须集中在一个文件，便于后续替换）。
- 不提供 `INSERT` 种子脚本到 schema.sql；测试数据单独放 `Deploy/Scripts/seed_dev.sql`（阶段 1 可只造 `player_character` 一条）。

## 十、与既有文档的冲突登记（本文裁决）

| 冲突点 | 旧文档 | 本文结论 |
| --- | --- | --- |
| 表名/主键 | `player_level_base` 等，`player_id varchar(64)` | 以 schema.sql 为准，`steam_id BIGINT` |
| 时间类型 | `datetime` | 全部 `BIGINT` Unix 秒 |
| Redis 同步节奏 | “每 5 分钟 Redis → MySQL” | 写路径同步落库，Redis 只做读缓存 |
| TcaplusDB | 赛季/交易/行为日志均存 TcaplusDB | 阶段 1 用 MySQL + JSONL，阶段 3 用 ClickHouse，不采购 TcaplusDB |
| 云存档加密 | “AES 加密”（未定算法） | AES-256-GCM，密钥走环境变量 |
