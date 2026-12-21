# 《无尽之塔》Steam发布版 - V2 服务边界文档

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.1 |
| 日期 | 2026-12-21 |
| 状态 | 已确认（8004 身份决策） |
| 文档类型 | 架构基线（服务边界 / 端口 / 契约归属 / 迁移顺序） |
| 基线 | 8 个独立 gRPC 进程（8001–8008）、`Server/Common/proto` 8 份契约、`Server/Config/service_config.json`、`DataLayer/MySQL/schema.sql`、UE5.3 客户端 |
| 约束 | 本文只定义设计边界，**不修改任何 proto/schema/config 源码**；实际改名与构建调整见 §5 迁移顺序 |

---

## 1. 目的与范围

本文固定 V2 的 8 进程边界、端口、数据所有权与契约归属，作为客户端、服务端、地图生成、联机爬塔与赛季榜单的共同基线。

本文只回答：

1. 8 个进程分别是谁、端口是多少、谁拥有哪类数据；
2. 8004 的身份与技能共鸣的归属；
3. 哪些契约/表受影响，迁移按什么顺序推进；
4. 与两份增补（联机爬塔、地图生成）的引用关系。

不在本文范围：具体 RPC 字段设计、表结构变更、代码实现与部署脚本。

---

## 2. 已确认决策：8004 身份

| 决策项 | 结论 | 状态 |
| --- | --- | --- |
| 8004 服务身份 | **ItemService（道具/背包/掉落/结算入库）** | **已确认（2026-12-21）** |
| 技能共鸣归属 | **并入 8002 SkillSystemService** | **已确认（2026-12-21）** |
| 端口 | **8004 不变** | **已确认（2026-12-21）** |
| 决策编号 | **D-V2-8004** | 已确认 |

**决策含义**：

- `SkillResonanceService` 不再作为独立进程；其职责（标签匹配、共鸣等级/加成、共鸣数据读取）迁入 8002，与技能标签、熟练度同域。
- 8004 改为 `ItemService`，成为道具实例、背包/装备、掉落快照与结算入库的**唯一写入方**。
- 端口仍为 8004；不新增第 9 个业务进程。
- `player_resonance` 表结构不变，归属方由 8004 改为 8002；8004 不再读写该表。
- 旧 `skill_resonance.proto` 契约退役，新增 `item.proto`（文件名以实际落码为准）；两者不并行提供同一批 RPC。

**仓库现状与目标差异**（截至本文日期）：

| 项 | 仓库现状 | 目标状态 | 处置 |
| --- | --- | --- | --- |
| `Server/Config/service_config.json` 8004 | `SkillResonanceService` | `ItemService` | 迁移 M-V2-03 改名，端口不变 |
| `Server/Common/include/CommonDef.h` 8004 常量 | `SKILL_RESONANCE` | `ITEM` | 迁移 M-V2-03 |
| `Server/Services/SkillResonance/` | 独立目标 | 迁入 `Services/SkillSystem` 或保留为 8002 子模块 | 迁移 M-V2-02 |
| `Server/Common/proto/skill_resonance.proto` | 独立契约 | 退役，不再新增调用方 | 迁移 M-V2-04 归档 |
| `Server/Common/proto/item.proto` | 不存在 | 新增（由联机增补定义） | 迁移 M-V2-01 |
| `DataLayer/MySQL/schema.sql` | `player_resonance` 存在，无 item 表 | 表结构不变；item 表由联机增补以“新增表”方式提出 | 不在本文改 schema |

---

## 3. V2 八进程边界（目标状态）

| 端口 | 服务 | 核心职责 | 数据所有权 | 主要契约 |
| --- | --- | --- | --- | --- |
| 8001 | CharacterGrowthService | 角色等级、属性、成长 | `player_character` | `character_growth.proto` |
| 8002 | SkillSystemService | 技能体系 + **技能共鸣**（原 8004 职责） | `player_skills`、`player_proficiency`、`player_resonance` | `skill_system.proto`（扩展共鸣 RPC） |
| 8003 | TowerClimbService | 塔目录、进度、队伍/运行编排、DS 控制面、结算编排 | `player_tower_progress`、`tower_run` 等 | `tower_climb.proto`、`session.proto`（新增） |
| 8004 | **ItemService** | 背包/装备、道具实例、掉落快照、结算入库 | `item_instance`、`item_ledger`、`item_drop_snapshot`（新增方案） | `item.proto`（新增） |
| 8005 | SeasonService | 赛季、无限塔开关、主榜/周榜、归档 | `season_*`、周榜表 | `season.proto` |
| 8006 | TradingService | 自由交易、挂单/成交 | `trade_listings`、`trade_history` | `trading.proto` |
| 8007 | SteamService | Steam 登录/好友/Lobby/排行榜同步 | `steam_leaderboards` | `steam.proto` |
| 8008 | AntiCheatService | 赛后审计、资格判定、封禁 | `violation_records`、`player_anti_cheat_status` | `anti_cheat.proto` |

**边界原则**：

- 8003 是 Run 状态与层进度的唯一所有者；8004 是道具实例的唯一写入方；8005 是榜单的唯一写入方；8008 只做审计与资格，不写战斗/道具事实。
- DS 是运行时布局、战斗、掉落的唯一权威；8 个 gRPC 进程不参与实时战斗模拟。
- 客户端只做输入与表现，不本地生成权威布局、不提交权威伤害/掉落/层数。

---

## 4. 受影响的契约与数据归属

> 本节只给方案，**不修改契约文件**。

| 契约/数据 | 影响 | 处置 |
| --- | --- | --- |
| `Server/Common/proto/skill_resonance.proto` | 8004 改名后不再由 8004 提供 | 归档；共鸣 RPC 迁入 `skill_system.proto`，旧调用方按版本兼容窗口切换 |
| 新增 `item.proto` | 8004 新契约 | 由联机增补 §6.2 定义；`ItemService` 提供背包/快照/结算入库/回滚/补发 |
| `skill_system.proto` | 增加共鸣相关 RPC/字段 | 加法扩展；旧 `skill_resonance.proto` 调用方在窗口期内由 8002 兼容或网关转发 |
| `tower_climb.proto` | 结算编排需要 8004 | 只加字段/RPC，不改既有语义；`CommitRunDrops` 在 `item.proto` |
| `season.proto` | 榜单/周榜 | 加法扩展；不涉及 8004 |
| `anti_cheat.proto` | 道具异常审计 | 复用现有字段；8008 不直连 8004 写数据 |
| `DataLayer/MySQL/schema.sql` 的 `player_resonance` | 归属从 8004 改为 8002 | **表结构不变**；只改代码访问方 |
| `DataLayer/MySQL/schema.sql` item 表 | 仓库当前不存在 | 由联机增补提出新增表方案；本文不改 schema |

**兼容性口径**：

- 端口不变，客户端按“服务名 + 版本”发现服务；旧客户端若仍调用 `SkillResonanceService`，在兼容窗口内由网关转发到 8002，窗口结束后返回明确弃用错误。
- 8004 不保留 `SkillResonance` 的 RPC 别名，避免“同一端口两套语义”导致审计混乱。
- 回滚只回滚部署镜像与配置，不回滚已写入的 item 数据；道具写入使用 outbox，切换失败时暂停入库。

---

## 5. 迁移顺序（M-V2）

| # | 迁移动作 | 涉及文件 | 前置 | 验收 | 回滚 |
| --- | --- | --- | --- | --- | --- |
| M-V2-01 | 新增 `item.proto` 与 `ItemService` 目标骨架（不接流量） | `Server/Common/proto/item.proto`、`Server/Services/Item/**`、CMake 目标 | 联机增补 §6.2 评审通过 | 可编译、健康检查通过、无调用方 | 移除目标，不影响现网 |
| M-V2-02 | 共鸣职责迁入 8002：`skill_system.proto` 加法扩展；`player_resonance` 访问方改为 8002 | `skill_system.proto`、`Services/SkillSystem/**` | M-V2-01 | 共鸣 RPC 回归通过；8004 不再读写 `player_resonance` | 8002 回退旧版本，8004 旧镜像保留 |
| M-V2-03 | 8004 改名：`service_config.json`、`CommonDef.h`、CMake 目标、部署名从 `SkillResonanceService` 改为 `ItemService`；**端口保持 8004** | 配置/常量/CMake/部署清单 | M-V2-02 | 8004 健康检查为 ItemService；端口未变；服务发现正确 | 回切旧配置与旧镜像 |
| M-V2-04 | 旧 `skill_resonance.proto` 归档；网关兼容转发窗口开启 | proto 归档目录、网关路由 | M-V2-03 | 旧客户端在窗口内可用；新客户端只走新契约 | 恢复旧 proto 与路由 |
| M-V2-05 | 关闭兼容窗口；删除 8004 的旧共鸣路由；完成监控与文档收尾 | 网关、监控、文档 | M-V2-04 + 一个赛季 | 无旧调用；告警无异常 | 保留只读归档，不再回切 |

**顺序理由**：

1. 先有新契约与骨架，再迁职责，最后改身份，避免 8004 在同一时刻既换语义又换实现；
2. 共鸣先并入 8002，8004 才能空出为道具域；
3. 端口不变降低客户端与服务发现风险；
4. 旧契约保留一个兼容窗口，避免旧客户端直接断服。

---

## 6. 与两份增补的引用关系

| 文档 | 引用点 | 本文对应 |
| --- | --- | --- |
| 《概要设计增补：4 人联机爬塔与赛季无限塔层》 | A-02/A-03、C-16、M3、§5.2、§6.2 `item.proto` | D-V2-8004、§2、§4、§5 |
| 《概要设计增补：地图生成模块与工程质量体系接入》 | §1.4 服务边界、§1.6 掉落入库、C-16 | D-V2-8004、§2、§3 |

两份增补中的 8004 身份描述以本文为准；若出现“待拍板/建议”措辞，视为已由 D-V2-8004 关闭。

---

## 7. 风险与待办

| # | 风险/待办 | 响应 |
| --- | --- | --- |
| V2-R01 | 配置/常量/CMake 改名遗漏，导致 8004 仍起旧服务 | M-V2-03 用启动自检校验服务名与端口；部署清单 Review |
| V2-R02 | 旧客户端仍调用 `SkillResonanceService` | M-V2-04 兼容窗口 + 网关转发；监控旧调用量 |
| V2-R03 | 共鸣迁入 8002 后与技能事务边界不清 | 共鸣只读技能标签/熟练度；写操作仍由 8002 单事务处理 |
| V2-R04 | 8004 道具表尚未落 schema | 联机增补先给新增表方案；落码前完成评审，不在本文改 schema |
| V2-R05 | 回滚时 item 数据与旧服务语义冲突 | 道具写入 outbox；切换失败暂停入库，保留事件 |

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：V2 八进程边界、端口、数据所有权、契约归属 | 架构 |
| v1.1 | 2026-12-21 | **已确认 D-V2-8004**：8004 改名 ItemService，共鸣并入 8002，端口不变；新增受影响契约、迁移 M-V2-01–05、兼容与回滚、风险 | 架构 |
