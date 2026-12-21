# 《无尽之塔》Steam发布版 - 开放世界服务边界与共享契约（V2）

> 文档性质：架构决策记录（ADR）+ 共享契约说明 + 迁移 Runbook。
> 适用版本：玩法从“单人单塔按层爬”切换为“开放大世界 + 32 座塔 + 塔之石 / 天赋 / 掉落 / 合成”。
> 契约基线：`Server/Common/proto/common.proto`、`item.proto`、`world_tower.proto`；
> 数据结构基线：`DataLayer/MySQL/schema.sql` 的“V2 追加段”与 `DataLayer/MySQL/migrations/002_open_world_contract.sql`。
> 目标拓扑：`Server/Config/service_topology_v2.json`。

---

## 0. 结论先行

### 0.1 三个判定

| 问题 | 结论 | 理由摘要 |
| --- | --- | --- |
| 道具 / 背包 / 装备是否新增服务 | **新增 `ItemService`，占用 8004** | 物品实例是全局唯一资产，掉落、合成、交易都要求“扣材料 + 发物品 + 扣货币”在同一事务边界内完成；放进角色服务会形成写热点大服务，拆成三个服务会引入分布式事务 |
| 掉落 / 合成是否独立服务 | **并入 `ItemService`，不单独建进程** | 掉落是“按权重生成资产并入库”，合成是“扣资产再生成资产”，二者与背包同一张 `item_instance` 表、同一把玩家资产锁；独立服务只能靠跨进程补偿，复杂度大于收益 |
| 8004 端口从哪里来 | **`SkillResonanceService` 并入 `SkillSystemService`（8002）后释放 8004** | 共鸣是“读技能标签 + 纯计算”，唯一持久状态是 `player_resonance` 解锁记录，属于技能域；合并成本最低、失败域影响最小 |

**最终仍是 8 个进程、8001–8008 八个端口，不新增第 9 个进程。**

### 0.2 端口与进程边界（目标态）

| 端口 | 进程（二进制） | 承载的 gRPC 契约 | 职责 | 相对现状 |
| --- | --- | --- | --- | --- |
| 8001 | `CharacterGrowthService` | `CharacterGrowthService` | 基础等级、属性、经验、旧巅峰等级 | 不变，新增 `GrantExperience` |
| 8002 | `SkillSystemService` | `SkillSystemService` + `SkillResonanceService` | 技能、熟练度、共鸣 | **共鸣并入** |
| 8003 | `TowerClimbService`（二进制名保留） | `TowerClimbService` + `WorldTowerService` | 旧爬塔兼容 + 开放世界 / 32 塔 / 塔实例 / 塔之石插槽 / 塔天赋 | **扩展契约，不换进程** |
| 8004 | `ItemService`（新增） | `ItemService` | 道具模板、实例、背包、装备、钱包、掉落、合成 | **新增，接管 8004** |
| 8005 | `SeasonService` | `SeasonService` | 赛季、任务、排行榜 | 不变，新增分塔成绩 |
| 8006 | `TradingService` | `TradingService` | 挂单、交易、税 | 不变，新增实例托管 |
| 8007 | `SteamService` | `SteamService` | 登录、成就、云存档 | 不变 |
| 8008 | `AntiCheatService` | `AntiCheatService` | 行为与资产风控 | 不变，新增资产事件字段 |

### 0.3 本次改动的边界

本次提交只做**契约、表结构、拓扑计划、文档**，刻意不做以下事情，以保证现有 8 进程“不被新增破坏”：

- 不改 `Server/Config/service_config.json`（运行时仍读旧配置，8 个服务条目原样）；
- 不改任何既有服务的源码、`CMakeLists.txt`、`add_executable` 目标；
- 不 `ALTER`、不 `DROP` 既有的 13 张表；
- 不删除、不改写既有 `tower_climb.proto` 的字段与 RPC，只加注释；
- 不把 `ItemService` 注册进根 `CMakeLists.txt`，避免在 protoc 尚未接线时凭空多出一个不可构建目标。

> 现状说明：仓库当前仍处于“可读、可评审、不可构建”阶段——`Server/CMakeLists.txt` 尚未调用 protoc，`TowerClimbServiceImpl::SaveProgress` 还存在既有的 response 类型签名错误。这些是既有问题，本次不扩大范围修复；V2 契约不依赖它们即可评审与落库。

---

## 1. 现状差距盘点

| 领域 | 现状（Doc / schema / proto） | 新玩法要求 | 缺口 |
| --- | --- | --- | --- |
| 塔结构 | `player_tower_progress` 单行：`current_floor/highest_floor` | 32 座塔，每塔多阶段、多难度、可并行挑战 | 无塔定义、无分塔进度、无实例 |
| 世界 | 无 | 开放大世界区域 / 分区 / 塔位 | 无区域、无塔位、无世界解锁 |
| 道具 | schema 无道具表；交易只有 `item_id` 模板 | 道具实例、堆叠、绑定、品质、词条 | 无模板、无实例、无背包 |
| 装备 | 无 | 槽位、装备/卸下、属性汇总 | 无槽位、无装备加成契约 |
| 掉落 | `GetFloorReward` 返回固定概率/固定经验 | 按掉落表、权重、难度、幸运、保底结算 | 无掉落表、无掉落流水 |
| 合成 | 文档提到“技能碎片合成”，无契约/表 | 配方、材料校验、成功率、产物品质 | 无配方、无合成记录 |
| 塔之石 | 无 | 可镶嵌、提供天赋点、受槽位/类型限制 | 无石头模板、无插槽契约 |
| 天赋 | 只有“赛季巅峰天赋”文档描述 | 塔内天赋树，按塔独立加点/重置 | 无树、无节点、无加点状态 |
| 交易 | `trade_listings.item_id` 为模板 ID | 必须锁定“具体那一个物品实例” | 无法防重复上架/复制 |
| 货币 | 无钱包表，交易价格无扣款依据 | 金币/水晶/赛季积分 | 无余额、无流水 |

结论：不是“给旧表加几个字段”能解决的，必须新增资产域与世界域的契约；但可以通过**纯追加表 + 新契约 + 同端口共存**做到零破坏迁移。

---

## 2. 架构决策

### 2.1 决策一：新增 `ItemService`，而不是并入角色服务

**选定方案**：`ItemService` 作为独立进程，端口 8004，负责：

- 道具模板与实例（`item_template` / `item_instance`）；
- 背包容量与格子（`player_inventory`）；
- 装备槽位（复用 `item_instance.location_type=EQUIPMENT`）；
- 钱包与流水（`player_wallet` / `wallet_transaction`）；
- 掉落表、保底、掉落结算（`drop_*`）；
- 合成配方与合成记录（`synthesis_*`）；
- 跨服务写操作幂等信封（`asset_operation`）。

**理由**：

1. **唯一权威**：一件物品只能有一个“当前所在位置”。把这个权威放在角色服务里，会让角色服务同时承担属性计算与资产写入，锁粒度从“角色行”退化成“角色 + 背包 + 装备 + 交易托管”，热点不可控。
2. **事务边界**：合成要求“校验材料 → 扣材料 → 扣货币 → 生成产物 → 写记录”一次成功；掉落要求“生成实例 → 入库 → 写发放流水”一次成功。它们与背包在同一服务内可以用一个 MySQL 事务完成，不需要 saga。
3. **交易防复制**：交易托管、上架、购买、取消都围绕 `item_instance_uid`。由资产服务统一裁决，`UNIQUE(owner, location_type, location_ref, location_slot)` 可以从数据库层阻止“同一实例同时出现在背包和挂单里”。
4. **扩容独立**：背包/掉落是读多写多且可独立分库分表的域；角色属性是低写高频读。两者混部会让扩容策略互相牵制。

**否决方案**：

- 并入 `CharacterGrowthService`：会导致 8001 成为“角色 + 背包 + 装备 + 钱包 + 掉落 + 合成”的超级服务，违背单写者与失败隔离。
- 拆成 `ItemService` + `DropService` + `SynthesisService`：三个进程共享同一批资产表，要么跨库直连（禁止），要么引入分布式事务/消息最终一致；在 1000 CCU 的目标规模下，收益不足以抵消复杂度。

### 2.2 决策二：`SkillResonanceService` 并入 `SkillSystemService`，释放 8004

**依据**：

- 共鸣的输入是“已装备技能标签 + 技能等级/熟练度”，状态只有 `player_resonance` 的解锁标记；
- 三个 RPC（`CheckResonance` / `GetResonanceList` / `GetResonanceBonus`）都是读或纯计算，没有独立写热点；
- 共鸣与技能同一领域，合并后“装备技能 → 触发共鸣 → 记录图鉴”可在同一进程内完成，少一次跨进程调用。

**兼容方式**：

- `skill_resonance.proto` **不改**，包名、消息、RPC 全部保留；
- 8002 进程同时注册两个 gRPC service，服务发现按服务名而不是端口；
- 切换期独立 `SkillResonanceService` 进程可继续跑在 8004，直到 P2 完成地址切换后再停。

**否决方案**：合并 Steam 与 AntiCheat 释放端口——两者一个是登录鉴权关键路径，一个是高频风控路径，合并会放大失败域；合并 Season 与 CharacterGrowth——赛季排行榜有独立缓存/TcaplusDB 依赖，合并会把赛季峰值压力引到角色服务。

### 2.3 决策三：保留 `TowerClimbService` 进程，新增 `WorldTowerService` 契约

- 端口和二进制名不变，旧客户端、旧 RPC、旧 `CMakeLists.txt` 都不动；
- 同一个 gRPC Server 注册 `TowerClimbService` 与 `WorldTowerService` 两个 service；
- 旧 RPC 在 P3 前保持可用，P3 后建议只读，避免两套写路径；
- 新功能一律走 `world_tower.proto`，不再往 `tower_climb.proto` 加字段。

### 2.4 边界原则（所有 V2 服务共同遵守）

1. **单写者**：一张表只有一个服务写；其它服务只能通过 RPC 读写。
2. **无跨库**：禁止服务 A 直连服务 B 的库；跨域数据通过契约获取。
3. **无分布式事务**：本地 MySQL 事务 + `op_id` 幂等 + 可重试补偿；不做 XA。
4. **所有写 RPC 必带 `op_id`**：服务端先写 `asset_operation` / 业务流水，重复请求返回同一结果。
5. **客户端不可信**：掉落种子、随机结果、价格、税额、战力全部服务端计算；客户端只提交意图与战斗摘要。
6. **实时战斗不进 gRPC 服务**：开放世界与塔内战斗由 UE 世界服务器承载，gRPC 只做元数据、状态机与结算。

---

## 3. 端口与进程边界方案

### 3.1 目标拓扑表

见 `Server/Config/service_topology_v2.json`，与 0.2 节一致。关键变化只有三处：

1. 8002 进程多注册一个 `SkillResonanceService`；
2. 8003 进程多注册一个 `WorldTowerService`；
3. 8004 从“独立共鸣进程”改为“新增 `ItemService` 进程”。

### 3.2 切换阶段

| 阶段 | 目标 | 关键动作 | 回滚 |
| --- | --- | --- | --- |
| P0（本次） | 契约落地 | 合并 proto、执行 002/003、更新文档；运行时零变化 | 不涉及运行时 |
| P1 | 影子运行 | `ItemService` 以 8009 开发端口启动，只做内网旁路校验 | 停 8009 |
| P2 | 端口切换 | 8002 内嵌共鸣 → 服务发现改 8002 → 停旧共鸣释放 8004 → `ItemService` 监听 8004 → 8003 上线 `WorldTowerService` | 服务发现改回；`ItemService` 退回 8009；重启旧共鸣 |
| P3 | 旧契约退役 | 旧爬塔 RPC 只读；旧模板挂单自然过期；评估删除独立共鸣构建目标 | 保留旧二进制与旧表，不回滚数据库 |

**P2 顺序不能颠倒**：必须先让 8002 接管共鸣并完成服务发现切换，确认无 8004 流量后，才能停止旧进程并让 `ItemService` 绑定 8004，否则会端口冲突。

### 3.3 进程数与依赖约束

- 进程总数：8；端口范围：8001–8008；
- 新服务只依赖 **MySQL 8.0 + Redis 6.0**，不依赖 TcaplusDB，避免“客户端缺失导致起不来”的纸面依赖；
- 服务端目标平台：Windows x64（MSVC 2022）与 Linux x64（Ubuntu 22.04 / SteamOS 运行时）；新服务不得使用 Windows 专有 API；
- 客户端仍只发 Win64，服务端跨平台不影响客户端构建。

---

## 4. 领域模型

### 4.1 道具与背包

**模板与实例分离**：

- `item_template`：静态配置（品类、稀有度、堆叠上限、绑定规则、可交易、装备槽、基础属性、版本）；
- `item_instance`：玩家持有的一件/一堆物品，主键 `instance_uid`（ULID，26 字符，字典序可排序，无中心发号器）。

**位置模型**（`item_instance` 四列）：

| 列 | 含义 | 示例 |
| --- | --- | --- |
| `owner_steam_id` | 当前归属 | `7656119...` |
| `location_type` | 位置类型 | `1 BAG` / `2 EQUIPMENT` / `3 TOWER_SOCKET` / `4 TRADE_ESCROW` / `5 MAIL` / `6 VOID` |
| `location_ref` | 宿主引用 | 塔孔=`tower_id`；挂单=`listing_id`；邮件=`mail_id`；背包/装备为空 |
| `location_slot` | 宿主内序号 | 背包格、装备槽位、塔孔序号、邮件附件序号 |

唯一键 `uk_item_location(owner_steam_id, location_type, location_ref, location_slot)` 是防复制/防重复上架的最后一道数据库闸门。

**堆叠**：可堆叠品共享一行，`quantity` 为数量；`max_stack` 来自模板。拆分使用 `SplitStack`，合并由 `AddItem(auto_stack=true)` 或背包整理完成。

**绑定**：模板 `bind_type` 决定“拾取绑定/装备绑定”；实例 `bind_state` 记录当前状态。交易准入同时校验模板 `tradable` 与实例 `bind_state`。

**并发**：`version` 乐观锁；所有扣减使用 `UPDATE ... SET quantity = quantity - ? WHERE instance_uid = ? AND quantity >= ?`，受影响行数为 0 即失败。

### 4.2 装备

装备不单独建表，复用位置模型：

- `location_type=EQUIPMENT`，`location_slot=EquipmentSlot`（头/胸/腿/手/脚/主手/副手/项链/戒指 1/戒指 2）；
- 唯一键保证同一槽位只有一件；
- `EquipItem` 与 `UnequipItem` 内部就是一次 `MoveItem`，被替换的装备回到背包并由 `displaced` 返回；
- `GetEquipmentBonus` 只返回装备与词条提供的 `AttrModifier`，不返回角色基础属性；`CharacterGrowthService` 负责汇总并给出 `combat_power`。

### 4.3 钱包

- `player_wallet` 保存余额（金币/水晶/赛季积分），`BIGINT UNSIGNED`；
- `wallet_transaction` 是只追加流水，`delta` 有符号，`balance_after` 记录变更后余额；
- 系统回收（交易税、手续费）记 `steam_id=0` 的负向/正向流水，不建真实玩家钱包行；
- `UNIQUE(op_id, steam_id, currency_type)` 保证同一操作不会重复扣/发；
- 交易结算由 `ItemService.SettleTrade` 在**一个事务**内完成：买家扣款、卖家入账、系统税入账、物品从托管位移到买家背包。

### 4.4 掉落

- `drop_table` + `drop_table_entry`：权重、数量区间、稀有度区间、绑定、必掉标记、保底组、条件 JSON；
- `drop_binding`：把 `source_type + source_id + difficulty` 映射到掉落表；塔关卡也可由 `tower_stage.drop_table_id` 直接指定；
- `player_drop_pity`：按 `(steam_id, pity_group)` 累计保底计数；
- `drop_grant` + `drop_grant_item`：一次结算的发放流水，`op_id` 唯一；
- 随机种子由服务端用 `op_id` + 服务端密钥派生；请求里的 `rng_seed` 只作为“可复现调试”输入，默认 0；
- 掉落生成与入库在同一个事务里，生成失败不会留下半件物品。

### 4.5 合成

- `synthesis_recipe`：产物、数量、货币消耗、等级要求、成功率（basis point）、品质规则 JSON；
- `synthesis_recipe_material`：材料与数量、失败是否消耗；
- `synthesis_record`：`op_id` 唯一的合成流水；
- `Synthesize` 事务顺序：校验配方 → 锁材料行 → 校验数量 → 扣材料 → 扣货币 → 按成功率/品质规则生成实例 → 写记录；
- 失败时按 `consume_on_fail` 决定材料是否返还，货币与记录仍要落账。

### 4.6 开放世界与 32 座塔

- `world_zone` 自引用：`zone_type=1` 区域、`2` 开放世界分区、`3` POI；`parent_id` 形成树；
- `world_tower_placement`：塔在分区内的坐标、半径、入口 ID；
- `tower_definition`：32 行，`tower_id` 1–32；包含等级带、最大阶段、解锁类型/值、塔之石槽位数、天赋树 ID、掉落档案 ID；
- `tower_stage`：`(tower_id, stage, difficulty)` 唯一，配置阶段类型、推荐战力、BOSS、掉落表、通关条件；
- 种子数据采用 **4 区域 × 8 塔**，区域等级带 1–25 / 26–50 / 51–75 / 76–100，每塔 10 阶段，第 5 阶段精英、第 10 阶段 BOSS，解锁链为“通关前一座塔”。
- 首次登录时由 `WorldTowerService` 自动写入 `player_world_unlock(zone_id=1)` 与 `player_tower_unlock(tower_id=1)`；其余区域/塔按 `unlock_condition_json` 与 `tower_definition.unlock_type/unlock_value` 解锁。

### 4.7 塔实例

`tower_instance` 是“一次挑战”的状态机：

```
CREATED(1) --Start--> ACTIVE(2) --全阶段通关--> CLEARED(3)
                          |
                          +--失败/放弃--> FAILED(4)
任意非终态 --Close--> CLOSED(5)
CREATED/ACTIVE --超时--> EXPIRED(6)
```

- `instance_uid` ULID；`seed` 服务端生成；`world_server_id` / `world_server_endpoint` 指向承载实时战斗的 UE 世界服务器；
- `session_token` 只在创建响应返回一次，数据库只存 `session_token_hash`；
- `tower_instance_participant` 记录参与者与结果；`tower_instance_stage` 记录每阶段状态、尝试次数、战斗摘要；
- 断线重连用 `ListActiveTowerInstances` + `GetTowerInstance`；
- 实例过期由后台任务扫描 `state IN (CREATED, ACTIVE) AND expire_time_ms < now`。

### 4.8 塔之石

塔之石本质是 `item_template.category=4` 的道具实例，扩展信息放在：

- `tower_stone_template`：`stone_type`、`talent_point_value`、词条池、镶嵌限制；
- `stone_affix_entry`：词条池的权重与数值区间；
- 实例的 `stone` 字段携带 `stone_type / talent_point_value / affixes`，由 `ItemService` 生成时写入；
- 镶嵌位置复用 `item_instance.location_type=TOWER_SOCKET`、`location_ref=tower_id`、`location_slot=孔位`。

**所有权切分**：

- “石头在哪、属于谁”由 `ItemService` 唯一裁决；
- “这个孔能不能镶、需要什么类型、镶上后给多少天赋点”由 `WorldTowerService` 校验与计算；
- `SocketTowerStone` 是两阶段：WorldTower 校验 → `ItemService.MoveItem` → WorldTower 重算天赋点。第二步失败可安全重试，因为 `MoveItem` 带 `op_id` 幂等。

**槽位解锁规则**：由 `tower_definition.rule_config_json.slot_unlock_stages` 配置，数组第 i 项表示第 i 个孔在该阶段首通后解锁；默认 `[1,3,5,7,9,10]`。未配置时按 `min(stone_slots, 1 + highest_stage / 2)` 兜底。`TowerSocketInfo.unlocked` 必须由该规则计算，不能由客户端上报。

### 4.9 塔天赋

- `tower_talent_tree`：树版本；当前种子为 4 棵区域共享树（101–104），`tower_id=0` 表示共享；
- `tower_talent_node`：节点、层级、最大等级、点数消耗、前置节点 JSON、所需塔之石类型、效果 JSON、UI 坐标；
- `player_tower_talent`：玩家在某个塔的节点等级；
- `player_tower_talent_state`：该塔的总点数、已用点数、重置次数、版本；
- 总点数 = 通关首通奖励 + 已镶嵌塔之石的 `talent_point_value` 之和；每次镶嵌/卸下都重算并写回，查询时以 `ItemService.ListHostItems` 为准做校验；
- 首通奖励由 `tower_definition.rule_config_json.talent_point_per_stage` 配置（默认每阶段首通 1 点），只在 `first_clear=true` 时发放；
- 重置：校验金币/道具消耗 → 删除该塔加点 → `respec_count + 1` → 返回新状态。

### 4.10 旧单塔兼容

- `player_tower_progress` 保留，语义冻结为“旧客户端单塔进度”；
- 旧 `TowerClimbService` 的 5 个 RPC 保留，读旧表；
- 新 `WorldTowerService` 读新表，不双写旧表，避免两套真相；
- 旧进度迁移到 1 号塔是产品决策，`003_seed_open_world.sql` 只提供注释掉的示例，默认不执行。

---

## 5. 数据所有权矩阵

### 5.1 既有 13 张表（结构未改）

| 表 | 写入方 | 说明 |
| --- | --- | --- |
| `player_character` | CharacterGrowth(8001) | 基础等级、属性、赛季等级 |
| `player_skills` | SkillSystem(8002) | 技能库、装备槽 |
| `player_proficiency` | SkillSystem(8002) | 熟练度 |
| `player_resonance` | SkillSystem(8002) | 共鸣图鉴（原 8004 合并后归此） |
| `player_tower_progress` | WorldTower(8003) | **兼容冻结**，仅旧 RPC 读写 |
| `season_tasks` | Season(8005) | 赛季任务 |
| `trade_listings` | Trading(8006) | 旧挂单；V2 新挂单另写 `trade_listing_asset` |
| `trade_history` | Trading(8006) | 交易历史 |
| `player_achievements` | Steam(8007) | 成就 |
| `steam_leaderboards` | Steam(8007) | Steam 排行榜同步 |
| `player_cloud_saves` | Steam(8007) | 云存档 |
| `player_anti_cheat_status` | AntiCheat(8008) | 风控状态 |
| `violation_records` | AntiCheat(8008) | 违规记录 |

### 5.2 新增 34 张表

| # | 表 | 归属 | 用途 | 关键索引/约束 |
| --- | --- | --- | --- | --- |
| 1 | `schema_migration` | DBA | 迁移版本 | PK `version` |
| 2 | `item_template` | Item(8004) | 道具模板 | `uk_item_code`、`(category, rarity)` |
| 3 | `item_instance` | Item(8004) | 物品实例 | `uk_item_location`、`(owner, item, location)` |
| 4 | `player_inventory` | Item(8004) | 背包容量/版本 | PK `steam_id` |
| 5 | `player_wallet` | Item(8004) | 三币种余额 | PK `steam_id` |
| 6 | `wallet_transaction` | Item(8004) | 货币流水 | `uk(op_id, steam_id, currency)` |
| 7 | `asset_operation` | Item(8004) | 跨服务幂等信封 | PK `op_id`、`(steam, time)` |
| 8 | `tower_stone_template` | Item(8004) | 塔之石模板 | `uk_stone_item`、`stone_type` |
| 9 | `stone_affix_entry` | Item(8004) | 词条池 | `pool_id` |
| 10 | `drop_table` | Item(8004) | 掉落表 | `uk_drop_code` |
| 11 | `drop_table_entry` | Item(8004) | 掉落条目 | `drop_table_id`、`item_id` |
| 12 | `drop_binding` | Item(8004) | 来源→掉落表 | `uk(source, id, diff_min, diff_max)` |
| 13 | `player_drop_pity` | Item(8004) | 保底计数 | PK `(steam, pity_group)` |
| 14 | `drop_grant` | Item(8004) | 发放流水 | `uk_op_id`、`(steam, time)` |
| 15 | `drop_grant_item` | Item(8004) | 发放明细 | `grant_id`、`instance_uid` |
| 16 | `synthesis_recipe` | Item(8004) | 配方 | `uk_recipe_code` |
| 17 | `synthesis_recipe_material` | Item(8004) | 配方材料 | `recipe_id` |
| 18 | `synthesis_record` | Item(8004) | 合成流水 | `uk_op_id` |
| 19 | `world_zone` | WorldTower(8003) | 区域/分区/POI | `uk_zone_code`、`parent_id` |
| 20 | `world_tower_placement` | WorldTower(8003) | 塔位 | `uk_tower`、`zone_id` |
| 21 | `tower_definition` | WorldTower(8003) | 32 塔定义 | `uk_tower_code`、`zone_id` |
| 22 | `tower_stage` | WorldTower(8003) | 阶段配置 | `uk(tower, stage, difficulty)` |
| 23 | `player_world_unlock` | WorldTower(8003) | 区域解锁 | PK `(steam, zone)` |
| 24 | `player_tower_unlock` | WorldTower(8003) | 塔解锁 | PK `(steam, tower)` |
| 25 | `player_tower_clear` | WorldTower(8003) | 分塔进度 | PK `(steam, tower, difficulty)`、排名索引 |
| 26 | `tower_instance` | WorldTower(8003) | 塔实例 | PK `instance_uid`、`(owner, state)` |
| 27 | `tower_instance_participant` | WorldTower(8003) | 参与者 | `uk(instance, steam)` |
| 28 | `tower_instance_stage` | WorldTower(8003) | 阶段状态 | `uk(instance, stage)` |
| 29 | `tower_talent_tree` | WorldTower(8003) | 天赋树 | PK `tree_id` |
| 30 | `tower_talent_node` | WorldTower(8003) | 天赋节点 | `(tree, tier)` |
| 31 | `player_tower_talent` | WorldTower(8003) | 玩家加点 | PK `(steam, tower, node)` |
| 32 | `player_tower_talent_state` | WorldTower(8003) | 点数状态 | PK `(steam, tower)` |
| 33 | `trade_listing_asset` | Trading(8006) | 挂单-实例关联 | PK `listing_id`、`instance_uid` |
| 34 | `season_tower_score` | Season(8005) | 分塔成绩 | `uk(season, tower, steam)`、排名索引 |

### 5.3 类型与命名约定

- 实例/流水 ID：`CHAR(26) ascii_bin`（ULID），不用自增做业务主键；
- 时间：新增表统一 `BIGINT UNSIGNED` epoch **毫秒**，列名 `*_time_ms`；旧表保持秒级 `*_time`，不混用；
- 配置/词条：`JSON` 列，避免为每种词条建列；需要检索的字段才提升为关系列；
- 外键：不建物理外键，跨服务引用由应用层校验；
- 字符集：表 `utf8mb4`，ID/编码列显式 `ascii`；
- 金额：钱包 `BIGINT UNSIGNED`，流水 `delta` 用有符号 `BIGINT`；
- 布尔：`TINYINT(1)`，与既有 schema 一致。

---

## 6. schema 变更与迁移

### 6.1 原则

1. **纯追加**：新增 34 张表；既有 13 张表零 `ALTER`、零 `DROP`；
2. **幂等**：全部 `CREATE TABLE IF NOT EXISTS`；种子用 `INSERT IGNORE`；
3. **可回滚**：新表与旧代码解耦，回滚只需停新服务，不删表、不改数据；
4. **不锁旧表**：MySQL 8 `CREATE TABLE` 不触发表重建；迁移可在业务低峰在线执行。

### 6.2 迁移顺序

| 步骤 | 动作 | 校验 |
| --- | --- | --- |
| 0 | 全量备份 `endless_tower` | 备份可恢复 |
| 1 | 执行 `migrations/002_open_world_contract.sql` | `SELECT COUNT(*) FROM information_schema.tables WHERE table_schema='endless_tower'` 增加 34 |
| 2 | 执行 `migrations/003_seed_open_world.sql` | 32 塔、320 阶段、4 树、28 节点、32 掉落表 |
| 3 | P1 影子启动 `ItemService:8009` | 健康检查、读写影子流量 |
| 4 | P2 切换 8002/8004/8003 | 服务发现、端口、旧 RPC 回归 |
| 5 | 观察 1 个版本周期 | 无资产异常后进入 P3 |

**注意**：`002` 与 `schema.sql` 的 V2 追加段必须保持一致；新环境直接跑 `schema.sql` + `003`，存量环境跑 `002` + `003`。

### 6.3 数据兼容策略

- **不做双写**：新表与旧表各有一个写者，避免“双写失败导致两套真相”；
- **旧读保留**：旧 `TowerClimbService` 读 `player_tower_progress`，旧 `TradingService` 读 `trade_listings.item_id`；
- **新读新表**：`WorldTowerService` / `ItemService` 只读写新表；
- **旧挂单自然过期**：`trade_listings` 中 `item_id` 挂单不迁移，P3 后只接受 `item_instance_uid`；
- **旧进度不自动映射**：楼层与阶段不是同一量纲，需策划确认；`003` 中只保留注释示例；
- **存量玩家补行**：`003` 为 `player_character` 中的玩家补 `player_inventory` / `player_wallet` 零值行，幂等。

### 6.4 回滚

- 数据库：不回滚、不删表；新表保留不影响旧代码；
- 服务：P2 回滚按“服务发现改回 8004 → 停 `ItemService` → 重启独立共鸣”执行；
- 资产：若 `ItemService` 已产生新数据，回滚后由只读工具导出，不做反向写旧表。

### 6.5 验证 SQL

```sql
-- 表数量：应为 47（13 旧 + 34 新）
SELECT COUNT(*) FROM information_schema.tables
WHERE table_schema = 'endless_tower' AND table_type = 'BASE TABLE';

-- 32 座塔
SELECT COUNT(*) FROM tower_definition;

-- 320 个阶段（32 塔 × 10 层）
SELECT COUNT(*) FROM tower_stage;

-- 4 棵天赋树、28 个节点
SELECT COUNT(*) FROM tower_talent_tree;
SELECT COUNT(*) FROM tower_talent_node;

-- 掉落表与条目
SELECT COUNT(*) FROM drop_table;
SELECT COUNT(*) FROM drop_table_entry;

-- 迁移版本
SELECT * FROM schema_migration;
```

### 6.6 容量与索引

- 预估：1000 CCU、人均 300 件实例 → `item_instance` 30 万行；`drop_grant_item` 按赛季归档；`wallet_transaction` 按季度归档；
- 热索引：`item_instance.uk_item_location`、`(owner_steam_id, item_id, location_type)`；`tower_instance.(owner, state)`、`(state, expire)`；`season_tower_score.(season, tower, score DESC)`；
- 归档：掉落/合成/货币流水后续可迁 TcaplusDB 或按月分区，但**启动不依赖 TcaplusDB**；
- 慢查询红线：背包首页查询必须走 `(owner, location_type, location_slot)`，禁止全表扫。

---

## 7. proto 契约变更

### 7.1 新增文件

| 文件 | package | 作用 |
| --- | --- | --- |
| `common.proto` | `endless_tower.common.v1` | 跨服务枚举与值对象：品类、稀有度、位置、槽位、货币、掉落来源、操作状态、石头/天赋类型、分页、属性修正、词条、掉落引用 |
| `item.proto` | `endless_tower.item.v1` | `ItemService` 25 个 RPC：模板、背包、实例、装备、钱包、交易结算、掉落、合成 |
| `world_tower.proto` | `endless_tower.world_tower.v1` | `WorldTowerService` 20 个 RPC：世界地图、32 塔、塔实例、塔之石插槽、塔天赋 |

### 7.2 既有文件增量

| 文件 | 变更 | 兼容性 |
| --- | --- | --- |
| `character_growth.proto` | 新增 `GrantExperience` RPC；`GetPlayerInfoResponse` 新增 `combat_power=10` | 只加 RPC/字段，旧字段号不变；旧实现不覆盖新 RPC 时返回 UNIMPLEMENTED |
| `trading.proto` | `CreateListingRequest` 新增 `item_instance_uid=4`、`op_id=5`；`CancelListingRequest` 新增 `op_id=3`；`ListingInfo` 新增 `item_instance_uid=6`、`quantity=7`；`PurchaseItemRequest` 新增 `op_id=4`、`trade_id=5`；`PurchaseItemResponse` 新增 `trade_id=3`、`item_instance_uid=4` | 只加字段，旧客户端/旧挂单继续可用 |
| `season.proto` | 新增 `SubmitTowerScore` RPC；`GetLeaderboardRequest` 新增 `tower_id=1`、`season_id=2`、`limit=3`；`LeaderboardEntry` 新增 `tower_id=6`、`stage_reached=7`、`score_value=8` | 只加字段/RPC |
| `anti_cheat.proto` | `ReportPlayerActionRequest` 新增 `detail_json=4`、`op_id=5`；`ReportPlayerActionResponse` 新增 `case_id=3` | 只加字段 |
| `tower_climb.proto` | 仅加 LEGACY 注释，字段/RPC 不变 | 完全兼容 |
| `skill_system.proto` / `skill_resonance.proto` / `steam.proto` | 不变 | 完全兼容 |

### 7.3 兼容规则

1. 字段号只增不改，永不复用；删除字段必须 `reserved`；
2. 新契约使用版本化 package（`endless_tower.<domain>.v1`），旧契约保持原 package；
3. 生成 C++ 时，新类型位于 `endless_tower::item::v1::...` / `endless_tower::world_tower::v1::...`；旧契约仍使用原有全局命名；
4. `protoc` 的 include path 需包含 `Server/Common/proto`，新文件用 `import "common.proto"` / `import "item.proto"`；
5. 新增 RPC 的旧服务实现无需立即补齐；gRPC 默认返回 `UNIMPLEMENTED`，不会导致旧进程崩溃。

### 7.4 RPC 清单

**ItemService（8004）**

| 分组 | RPC |
| --- | --- |
| 模板 | `GetItemTemplates`、`GetItemTemplate` |
| 背包/实例 | `GetInventory`、`GetItemInstance`、`ListHostItems`、`AddItem`、`RemoveItem`、`MoveItem`、`SplitStack`、`ExpandInventory` |
| 装备 | `EquipItem`、`UnequipItem`、`GetEquipment`、`GetEquipmentBonus` |
| 钱包 | `GetWallet`、`AddCurrency`、`ConsumeCurrency`、`SettleTrade` |
| 掉落 | `PreviewDrops`、`RollDrops`、`GetDropHistory` |
| 合成 | `GetSynthesisRecipes`、`PreviewSynthesis`、`Synthesize`、`GetSynthesisHistory` |

**WorldTowerService（8003）**

| 分组 | RPC |
| --- | --- |
| 世界 | `GetWorldMap` |
| 塔 | `ListTowers`、`GetTowerDetail`、`UnlockTower` |
| 实例 | `CreateTowerInstance`、`JoinTowerInstance`、`GetTowerInstance`、`ListActiveTowerInstances`、`StartTowerInstance`、`CompleteTowerStage`、`FailTowerInstance`、`CloseTowerInstance` |
| 塔之石 | `GetTowerSockets`、`ListSocketableStones`、`SocketTowerStone`、`UnsocketTowerStone` |
| 天赋 | `GetTowerTalentTree`、`GetTowerTalentState`、`AllocateTowerTalent`、`ResetTowerTalent` |

### 7.5 错误码

沿用 `int32 error_code`，`CommonDef.h` 新增：

| 码 | 常量 | 含义 |
| --- | --- | --- |
| -100 | `INVENTORY_FULL` | 背包满 |
| -101 | `ITEM_NOT_FOUND` | 物品/实例不存在 |
| -102 | `INSUFFICIENT_QUANTITY` | 数量不足 |
| -103 | `ITEM_NOT_TRADABLE` | 不可交易/已绑定 |
| -104 | `INVALID_ITEM_LOCATION` | 位置非法/目标格被占 |
| -105 | `EQUIP_SLOT_MISMATCH` | 装备槽不匹配 |
| -106 | `CURRENCY_INSUFFICIENT` | 货币不足 |
| -107 | `RECIPE_NOT_FOUND` | 配方不存在 |
| -108 | `MATERIAL_INSUFFICIENT` | 合成材料不足 |
| -109 | `DROP_TABLE_NOT_FOUND` | 掉落表缺失 |
| -110 | `OPERATION_CONFLICT` | 同一 `op_id` 请求体不一致 |
| -111 | `TOWER_NOT_UNLOCKED` | 塔未解锁 |
| -112 | `TOWER_INSTANCE_NOT_FOUND` | 实例不存在 |
| -113 | `TOWER_INSTANCE_STATE_INVALID` | 实例状态不允许该操作 |
| -114 | `STONE_SLOT_OCCUPIED` | 孔位已占用 |
| -115 | `STONE_TYPE_MISMATCH` | 石头类型不匹配 |
| -116 | `TALENT_POINT_INSUFFICIENT` | 天赋点不足 |
| -117 | `TALENT_PREREQUISITE_MISSING` | 前置节点未点 |
| -118 | `VERSION_CONFLICT` | 乐观锁冲突，可重试 |

---

## 8. 关键流程与一致性

### 8.1 进入塔：创建实例

```
Client → WorldTower.CreateTowerInstance(op_id, steam_id, tower_id, mode, difficulty)
  1. 校验 player_tower_unlock / 等级 / 并发实例上限
  2. 读取 tower_definition、tower_stage，生成 seed
  3. 选择 world_server_endpoint（世界服务器分配器；当前可由 zone.world_server_group 映射）
  4. INSERT tower_instance(state=CREATED) + participant(owner)
  5. 返回 instance + session_token（仅此一次）
Client → WorldTower.StartTowerInstance(op_id)
  6. state: CREATED → ACTIVE, start_time_ms
  7. 返回实例；客户端带 session_token 连接世界服务器
```

### 8.2 通关阶段：掉落 → 经验 → 积分

```
Client/WorldServer → WorldTower.CompleteTowerStage(op_id, instance_uid, stage, result, elapsed, combat_digest)
  1. 校验实例归属、状态、stage 连续性、耗时下限
  2. 更新 tower_instance_stage(state=CLEARED)、tower_instance.current_stage
  3. 首通判断 → 更新 player_tower_clear / player_tower_unlock（解锁下一座塔）
  4. 调 ItemService.RollDrops(op_id + ":drop", context)
        - drop_table_id 来自 tower_stage
        - source_type=TOWER_STAGE, source_id=tower_id, stage, difficulty, luck_bp
        - ItemService 单事务：生成实例 → 入库 → drop_grant / drop_grant_item
  5. 调 CharacterGrowth.GrantExperience(op_id + ":exp", exp)
  6. 调 Season.SubmitTowerScore(op_id + ":score", season_id, tower_id, stage, time, score)
  7. 写 tower_instance_stage.combat_digest；返回 drops / exp / talent_points
```

**幂等**：每一步都用派生 `op_id`（`<op>:drop` / `:exp` / `:score`），WorldTower 崩溃后可整体重放；ItemService/CharacterGrowth/Season 各自幂等，不会重复发奖。

### 8.3 镶嵌塔之石 → 天赋点重算

```
Client → WorldTower.SocketTowerStone(op_id, steam_id, tower_id, slot, stone_uid)
  1. 校验塔已解锁、slot < tower_definition.stone_slots、slot 未被占
  2. 调 ItemService.GetItemInstance 校验石头归属/类型/未绑定
  3. 调 ItemService.MoveItem(op_id, target=TOWER_SOCKET, ref=tower_id, slot)
  4. 重算 talent points：player_tower_clear 首通奖励 + ListHostItems(TOWER_SOCKET) 的 talent_point_value
  5. UPSERT player_tower_talent_state
```

- 第 3 步成功、第 4 步失败：重试第 4 步即可；`MoveItem` 用同一 `op_id` 返回同一结果。
- 第 3 步失败：直接返回错误，不写天赋状态。
- 卸下反向执行，`UnsocketTowerStone` 把石头移回背包并重算。

### 8.4 合成

```
Client → Item.PreviewSynthesis(steam_id, recipe_id, count)   -- 只读，返回材料缺口
Client → Item.Synthesize(op_id, steam_id, recipe_id, count)
  1. 校验配方/等级/成功率
  2. SELECT ... FOR UPDATE 锁材料行（按 item_id + 数量聚合）
  3. 扣材料、扣货币（wallet_transaction）
  4. 按品质规则生成结果实例（affix_seed 由 op_id 派生）
  5. 写 synthesis_record(result_json)
  6. 同一事务提交
```

### 8.5 装备变更 → 属性重算

```
Client → Item.EquipItem(op_id, steam_id, instance_uid, slot)
  1. 校验模板 equip_slot、等级、绑定
  2. 旧装备 MoveItem 回背包，新装备 location=EQUIPMENT/slot
  3. 返回 equipped + displaced
Client → CharacterGrowth.GetPlayerInfo
  4. CharacterGrowth 调 Item.GetEquipmentBonus（Redis 缓存 30s）
  5. 基础属性 + 装备词条 → combat_power
```

**禁止反向依赖**：`ItemService` 不调用 `CharacterGrowth`，装备变更只提供“加成”，属性汇总是角色服务的职责。

### 8.6 交易托管与结算

```
上架：
  Trading.CreateListing(op_id, seller, item_instance_uid, price)
    1. 校验可交易/非绑定/价格区间/每日次数
    2. Item.MoveItem(op_id, target=TRADE_ESCROW, ref=listing_id)
    3. INSERT trade_listings + trade_listing_asset(escrow_state=1)

购买：
  Trading.PurchaseItem(op_id, listing_id, buyer)
    1. 校验买家余额、卖家/买家不同人、挂单状态
    2. Item.SettleTrade(op_id, trade_id, listing_id, buyer, seller, instance_uid, currency, price, tax)
         - 单事务：买家扣款 → 卖家入账 → 税入账 → 物品托管→买家背包
         - 校验 item_instance.location_type=TRADE_ESCROW 且 location_ref=listing_id
    3. UPDATE trade_listings.status=已售 + trade_listing_asset.escrow_state=2
    4. INSERT trade_history

取消：
  Trading.CancelListing(op_id, listing_id, seller)
    1. Item.MoveItem(op_id, target=BAG, ref='')
    2. UPDATE listing/asset = 已退回
```

**顺序**：先资产结算，后交易状态；若状态更新失败，用同一 `op_id` 重试 `SettleTrade` 得到已成功结果，再补状态。
**粒度**：V2 挂单以物品实例为单位，堆叠品整堆出售；暂不支持拆分挂单，避免同一实例被多个挂单引用。

### 8.7 幂等、重试与补偿

| 场景 | 机制 |
| --- | --- |
| 客户端重复点击 | `op_id` 由客户端/服务端生成；`asset_operation` / `drop_grant.uk_op_id` / `synthesis_record.uk_op_id` 拦截 |
| 服务间超时 | 调用方用同一 `op_id` 重试；被调方返回首次结果 |
| 跨服务部分成功 | 派生 `op_id`（`:drop` / `:exp` / `:score`）；先资产、后状态；失败可重放 |
| 并发改同一物品 | `version` 乐观锁 + `UPDATE ... WHERE version = ?`；冲突返回 `VERSION_CONFLICT` |
| 背包容量竞争 | `player_inventory.version` + 行锁；`AddItem` 单事务校验 |
| 实例重复创建 | `CreateTowerInstance` 的 `op_id` 唯一；同 `(steam, tower)` 活跃实例上限在 Redis/DB 双校验 |

### 8.8 Redis 键与锁

| 键 | 类型 | TTL | 用途 |
| --- | --- | --- | --- |
| `item:inv:{steam_id}` | hash | 60s | 背包首页缓存 |
| `item:inst:{uid}` | string | 300s | 实例详情缓存 |
| `item:op:{op_id}` | string | 24h | 幂等快速路径（DB 仍是权威） |
| `tower:def:all` | string | 1h | 32 塔定义 |
| `tower:inst:{uid}` | hash | 2h | 实例状态 |
| `tower:socket:{steam_id}:{tower_id}` | hash | 300s | 插槽布局 |
| `tower:talent:{steam_id}:{tower_id}` | hash | 300s | 天赋状态 |
| `drop:pity:{steam_id}:{group}` | counter | 30d | 保底计数 |
| `season:rank:{season_id}:{tower_id}` | zset | 赛季 | 分塔排行榜 |
| `lock:inv:{steam_id}` | string NX PX | 3s | 背包操作互斥 |
| `lock:op:{op_id}` | string NX PX | 10s | 幂等占位 |

> Redis 6.0 单实例即可；用 `SET key value NX PX`，不引入 Redlock。缓存失效采用“写后删”，TTL 兜底。

### 8.9 资产事件与反作弊

- `ItemService` 在 `asset_operation` / `drop_grant` / `synthesis_record` 落库后，异步写 Redis Stream（或日志采集）供 `AntiCheatService` 消费；
- `AntiCheat.ReportPlayerAction` 的 `action_type` 约定：`DROP_GRANT`、`SYNTHESIS`、`TRADE_SETTLE`、`TOWER_CLEAR`；`detail_json` 带 `op_id`、物品、数量、价格、耗时；
- 风控规则示例：短时间大量合成同一配方、掉落稀有度分布异常、交易价格显著偏离市场、塔通关耗时低于下限；
- 实时战斗目前是客户端权威，`combat_digest` 只能做“事后一致性”校验，不能替代世界服务器判定（见风险 10.1）。

---

## 9. 上线 Runbook

### 9.1 P0（本次提交）

1. 合并 3 个新 proto 与 4 个既有 proto 的增量字段；
2. 在测试库执行 `002`、`003`，跑 6.5 的验证 SQL；
3. 用 `protoc`（接入构建后）生成 C++/客户端桩，确认新旧 package 不冲突；
4. 现有 8 个服务源码与 `service_config.json` 不动，回归旧 RPC；
5. 评审 `service_topology_v2.json`，确认端口切换顺序。

### 9.2 P1 影子运行

- `ItemService` 用 `dev_port=8009` 启动，只读生产库的 `item_template`，写影子表/影子库；
- 用真实掉落/合成请求做旁路计算，对比“如果走新服务会发什么”，不落生产资产；
- 观察项：背包事务耗时、锁等待、`uk_item_location` 冲突、Redis 命中率。

### 9.3 P2 端口切换

```text
1. 部署 SkillSystemService（同时注册 SkillSystemService + SkillResonanceService）
2. 健康检查 8002 上两个 service 的 reflection
3. 服务发现：SkillResonanceService → 127.0.0.1:8002
4. 观察 8004 旧共鸣 QPS 归零
5. 停止独立 SkillResonanceService 进程
6. 启动 ItemService:8004，健康检查 + 客户端服务发现
7. 部署 TowerClimbService（同时注册 TowerClimbService + WorldTowerService）
8. 灰度客户端切 WorldTowerService；旧客户端继续走旧 RPC
```

### 9.4 P3 旧契约退役

- 旧 `TowerClimbService` RPC 改只读，或返回“请升级客户端”；
- `trade_listings` 旧模板挂单自然过期后，`CreateListing` 只接受 `item_instance_uid`；
- 评估删除独立 `SkillResonance` CMake 目标；`skill_resonance.proto` 永久保留，避免旧客户端无法回滚。

### 9.5 回滚清单

| 层级 | 动作 |
| --- | --- |
| 服务发现 | 共鸣地址改回 8004 |
| 进程 | 停 `ItemService`；重启独立 `SkillResonanceService`；`TowerClimbService` 用旧二进制 |
| 配置 | `service_config.json` 从未改动，无需回滚 |
| 数据库 | 不删表、不改旧表；新表保留只读 |
| 客户端 | 灰度开关切回旧 RPC |

### 9.6 冒烟用例

1. 旧 8 进程全部启动，旧 5+5+5+3+4+4+4+4 个 RPC 可用；
2. `ItemService.GetInventory` 对存量玩家返回 60 格空背包；
3. `WorldTower.ListTowers` 返回 32 座塔，1 号塔默认解锁；
4. `CreateTowerInstance` → `Start` → `CompleteTowerStage` 首通，掉落入库、经验增加、分塔积分写入；
5. 镶嵌/卸下塔之石，天赋可用点数增减正确；
6. 合成扣材料/扣金币/产物入库，重复 `op_id` 不重复扣；
7. 上架 → 购买 → 卖家到账、买家得物品、税额入账；取消挂单物品回背包；
8. 同一物品不能同时出现在背包与托管位（数据库唯一键验证）。

---

## 10. 风险与未决项

### 10.1 最高风险：没有权威世界服务器

仓库只有 gRPC 元服务，没有 UE 专用服务器/世界服务器实现；开放世界与塔内战斗目前只能客户端权威。后果：

- 客户端可伪造通关、掉落、耗时；
- `session_token` + `seed` + `combat_digest` 只能提高伪造成本，不能根治；
- 自由交易 + 掉落的经济系统会被脚本/工作室放大。

**建议**：P3 前落地 UE Dedicated Server（或至少服务端战斗校验/回放），由世界服务器持有 `session_token`、生成战斗随机、上报 `CompleteTowerStage`；gRPC 服务拒绝客户端直连结算接口，只接受世界服务器签名。该事项不在本次契约范围内，但必须在正式上线前决策。

### 10.2 组队/Party 服务缺失

`TowerMode.PARTY` 与 `party_id` 已预留，但没有 PartyService。当前只支持 SOLO；组队匹配、队长转移、跨服组队需要单独契约。建议在 P3 前补一个轻量 Party 服务，或先由世界服务器内存态承载。

### 10.3 TcaplusDB 客户端缺失

Season/Trading/AntiCheat 旧配置声明 TcaplusDB，但仓库无客户端。V2 新服务明确只依赖 MySQL + Redis；旧服务的 TcaplusDB 依赖应改为“可选归档”，否则测试环境起不来。该改造属于后续里程碑。

### 10.4 服务端 Linux 未验证

现有服务按 Windows/MSVC 编写。新服务应使用可移植 C++20，不引入 Windows 专有 API；建议 CI 同时跑 MSVC 2022 与 Ubuntu 22.04，Linux 作为专用服务器参考平台。

### 10.5 数值与内容风险

- 32 塔 × 10 阶段 = 320 条关卡配置，当前种子只给推荐战力与 BOSS 占位；
- 掉落权重、保底、合成成功率、天赋数值均为占位，需要策划配置表覆盖；
- 经济系统（金币产出/回收、交易税、合成消耗）需要模拟，避免通胀。

### 10.6 客户端改造

需要新增/改造：

- `InventoryManager`：背包、装备、钱包、合成 UI；
- `WorldTowerManager`：世界地图、32 塔、实例、插槽、天赋（可替换现有 `TowerManager` 的单塔模型）；
- 网络层：按服务名发现 8003/8004，处理新增错误码；
- 存档：云存档只存“进度摘要 + 资产版本号”，不再存完整背包，避免与服务器冲突。

本次不改客户端代码，避免影响 Win64 构建。

### 10.7 数据迁移决策

旧 `player_tower_progress` 是否映射到 1 号塔、旧 `highest_floor` 如何折算 `stage`，需要产品/策划确认；默认不迁移，老玩家保留旧 RPC 只读视图，新塔从 1 号塔重新开始。若决定迁移，使用 `003` 中注释脚本并在测试库验证。

---

## 11. 验收清单

- [ ] 端口仍为 8001–8008，进程数仍为 8；`service_config.json` 未被修改；
- [ ] 既有 13 张表结构逐字未变；新增 34 张表全部 `CREATE TABLE IF NOT EXISTS`；
- [ ] `002`、`003` 可重复执行，无 `ALTER` / `DROP TABLE`；
- [ ] 32 座塔、320 个阶段、4 棵天赋树、28 个节点、32 张掉落表；
- [ ] 所有写 RPC 都有 `op_id`；`asset_operation` / `drop_grant` / `synthesis_record` 有唯一约束；
- [ ] 旧 `tower_climb.proto` 字段与 RPC 未变；旧服务实现不需要改一行即可继续编译；
- [ ] 新 proto 的 `import` 路径为 `common.proto` / `item.proto`，include path 指向 `Server/Common/proto`；
- [ ] 文档已更新：概要设计（可落地版）、爬塔详细设计、自由交易详细设计、README；
- [ ] 已提交到非 `main` 分支，`main` 未改动。

---

## 12. 附录

### A. 32 座塔种子

| 区域 | 塔 ID | 名称 | 等级带 | 石槽 | 天赋树 |
| --- | --- | --- | --- | --- | --- |
| 晨曦原野 | 1–8 | 晨光 / 岩心 / 风语 / 溪流 / 苔庭 / 蜂巢 / 断崖 / 守望 | 1–25 | 3 | 101 |
| 灰烬峡谷 | 9–16 | 灰烬 / 熔渣 / 铁砧 / 焦土 / 烟囱 / 熔炉 / 黑曜 / 火种 | 26–50 | 4 | 102 |
| 苍穹回廊 | 17–24 | 云阶 / 星桥 / 雷池 / 风眼 / 浮岛 / 虹光 / 苍穹 / 天穹 | 51–75 | 5 | 103 |
| 星陨深渊 | 25–32 | 深渊 / 虚空 / 星陨 / 永夜 / 骸骨 / 低语 / 终焉 / 无尽 | 76–100 | 6 | 104 |

解锁链：1 号塔默认解锁；其余塔需通关前一座塔。每塔 10 阶段，第 5 阶段精英、第 10 阶段 BOSS。

### B. 契约 → 表映射

| 契约 | 主要表 |
| --- | --- |
| `ItemService.*Inventory/ItemInstance` | `item_template`、`item_instance`、`player_inventory` |
| `ItemService.*Equipment` | `item_instance`（location=EQUIPMENT） |
| `ItemService.*Wallet/SettleTrade` | `player_wallet`、`wallet_transaction`、`asset_operation` |
| `ItemService.*Drops` | `drop_table`、`drop_table_entry`、`drop_binding`、`player_drop_pity`、`drop_grant`、`drop_grant_item` |
| `ItemService.*Synthesis` | `synthesis_recipe`、`synthesis_recipe_material`、`synthesis_record` |
| `ItemService` 塔之石模板 | `tower_stone_template`、`stone_affix_entry` |
| `WorldTowerService.*World/Tower` | `world_zone`、`world_tower_placement`、`tower_definition`、`tower_stage` |
| `WorldTowerService.*Instance` | `tower_instance`、`tower_instance_participant`、`tower_instance_stage`、`player_tower_unlock`、`player_tower_clear` |
| `WorldTowerService.*Socket` | `item_instance`（location=TOWER_SOCKET）+ `tower_stone_template` |
| `WorldTowerService.*Talent` | `tower_talent_tree`、`tower_talent_node`、`player_tower_talent`、`player_tower_talent_state` |
| `TradingService.*` | `trade_listings`、`trade_history`、`trade_listing_asset` |
| `SeasonService.*` | `season_tasks`、`season_tower_score` |

### C. 术语

- **实例（instance）**：玩家实际持有的一件/一堆物品，`instance_uid` 唯一；与“模板 `item_id`”相对。
- **塔实例（tower instance）**：一次塔挑战的运行态，`instance_uid` 唯一，状态机见 4.7。
- **塔之石**：可镶嵌进塔孔的道具，提供天赋点与词条；归属在 ItemService，插槽规则在 WorldTower。
- **天赋点**：通关首通奖励 + 已镶嵌塔之石点数之和，按塔独立分配。
- **op_id**：幂等操作 ID（ULID），所有写 RPC 必带。
- **托管位**：`location_type=TRADE_ESCROW`，物品在挂单期间的真实位置。
