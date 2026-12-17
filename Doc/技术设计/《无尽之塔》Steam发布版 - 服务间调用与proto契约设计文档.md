# 《无尽之塔》Steam发布版 - 服务间调用与 proto 契约设计文档

> 文档定位：技术落地系列第 2 篇。定义 8 个服务之间的**调用方向、调用方式、超时/幂等/错误码**，以及 `Server/Common/proto/*.proto` 的编写与演进规则。本文是代码评审时“契约是否被破坏”的判定依据。

## 一、契约总则

### 1.1 传输与序列化

| 项 | 约定 |
| --- | --- |
| 协议 | gRPC（HTTP/2）unary 调用为主，阶段 1 不使用 streaming |
| 序列化 | protobuf（proto3） |
| 服务发现 | 阶段 1：配置静态地址（`ServiceClient`）；阶段 3：可替换为 DNS/注册中心，接口不变 |
| 客户端接入口 | 阶段 1：直连各服务端口；阶段 2：Gateway 统一入口 |
| 消息大小 | 单条 ≤ 4 MiB（`SetMaxReceiveMessageSize`），云存档等大对象走分片字段而非加大上限 |
| 压缩 | 默认不压缩；云存档 > 64 KiB 时开启 gzip |

**与既有文档的冲突处理**：概要设计 5.1 写“内部接口采用 UDP+TCP、数据格式 JSON”。proto 已经是 protobuf，且 JSON 无法承载强类型契约。**结论**：服务间与客户端-服务端一律 protobuf over gRPC；JSON 只用于配置文件、日志与运营后台。该修订已登记到概要设计。

### 1.2 proto 文件规范

1. 一个服务一份 proto，文件名 = 服务名蛇形（`character_growth.proto` ↔ `CharacterGrowthService`）。
2. `package` 与文件名一致，当前为 `CharacterGrowthService` 形式；**阶段 1 不改名**（改名会让 8 个服务的生成代码与 impl 同时返工，收益为零）。对外开放（Gateway）时再引入带版本命名空间 `et.character_growth.v1`，届时 proto 文件保留旧 package 作为 `deprecated`。
3. 每个文件头部必须有：`syntax = "proto3";`、`package`、注释块（服务名、owner、端口、依赖）。
4. 命名：`Service` 后缀服务名；RPC 用动词开头大驼峰；消息 `XxxRequest/Response`；字段蛇形小写。
5. 字段编号：1 保留给 `error_code`（响应）；发布后**禁止改号、禁止复用已删除编号**，删除字段必须写 `reserved`。
6. 时间统一 `uint64`（Unix 秒 UTC），金额/数量统一 `uint32`/`uint64`，禁止 `float` 表示货币。
7. 响应统一结构：`int32 error_code = 1;` + 业务字段。**不使用 gRPC status code 承载业务错误**（status 只表示传输层/框架层失败）。
8. 禁止在 proto 中放 `google.protobuf.Any` 或自由 JSON 字符串（云存档 `save_data` 例外，见 SteamService）。

### 1.3 错误码契约

当前 `Server/Common/include/CommonDef.h` 用 `namespace ErrorCode` 定义常量，而 `Server/Common/include/ErrorCode.h` 又定义了 `class ErrorCode`，两者同名；服务实现里写 `ErrorCode::DATABASE_ERROR` 会解析到类上，**必然编译失败**。统一方案：

```cpp
// Common/include/ErrorCode.h（重写：只声明函数，常量仍唯一定义在 CommonDef.h，避免重复定义）
#pragma once
#include <cstdint>
#include <string>
#include "CommonDef.h"   // namespace ErrorCode 的 -1~-10 常量只在这里定义

namespace ErrorCode
{
    std::string GetErrorMessage(int32_t error_code);
    int32_t FromGrpcStatus(int32_t grpc_status_code); // 避免头文件引入 grpc
}
```

> 不要在两个头文件里各写一份 `constexpr` 常量：`CommonDef.h` 已定义，重复定义会在同一 TU 内直接编译报错。`ErrorCode.h` 只补函数声明，实现放到 `ErrorCode.cpp`。

业务错误码规划（正数，按服务分段，阶段 1 可只实现已用到的）：

| 区间 | 归属 | 示例 |
| --- | --- | --- |
| `0` | 成功 | — |
| `-1 ~ -10` | 平台级（上述） | `-3` 数据库错误 |
| `1001~1099` | CharacterGrowth | `1001` 经验不足、`1002` 塔之心核不足、`1003` 属性点不足 |
| `2001~2099` | SkillSystem | `2001` 技能不存在、`2002` 槽位未解锁、`2003` 熟练度已达上限 |
| `3001~3099` | TowerClimb | `3001` 楼层不连续、`3002` 无进行中挑战 |
| `4001~4099` | SkillResonance | — |
| `5001~5099` | Season | `5001` 赛季未开启、`5002` 任务未完成 |
| `6001~6099` | Trading | `6001` 挂单不存在、`6002` 不可交易道具、`6003` 超过每日上限 |
| `7001~7099` | Steam | `7001` 会话无效、`7002` 云存档过大 |
| `8001~8099` | AntiCheat | `8001` 账号已封禁 |

### 1.4 鉴权与身份

- 所有 RPC 的 `steam_id` 由**调用方传入**，阶段 1 服务端不校验真伪（内网直连）；阶段 2 由 Gateway 注入 metadata `x-steam-id` + `x-session-token`，服务端校验 `SteamService.ValidateSession` 并忽略请求体中的 `steam_id`。
- `SteamService.ValidateSession` 是唯一的会话权威；其他服务不得自行解析 Steam ticket。
- 阶段 1 允许客户端直连，但**必须在服务端日志打印 `steam_id` 与来源 IP**，为阶段 2 的鉴权改造留证据链。

## 二、服务清单与 RPC 契约

字段级细节以 `Server/Common/proto/*.proto` 为准，下表只登记**语义、调用方、幂等性与失败语义**（这三个维度是代码评审中最容易出错、proto 又表达不出来的部分）。

### 2.1 CharacterGrowthService（8001）

| RPC | 调用方 | 语义 | 幂等 | 失败语义 |
| --- | --- | --- | --- | --- |
| `GetPlayerInfo` | 客户端、TowerClimb、Season、SkillSystem | 读角色快照（等级/属性点/四维） | 是 | 无记录时**创建默认角色**并返回，不返回 NOT_FOUND（避免首次登录链路失败） |
| `LevelUp` | 客户端（阶段 1）、TowerClimb（目标态） | 增加经验并结算升级 | 否（需幂等键） | 经验/心核不足返回 `1001/1002`，不修改数据 |
| `AllocateAttribute` | 客户端 | 分配属性点 | 否 | `1003` 点数不足；单次 `points` 必须 1..剩余点数 |
| `ResetAttribute` | 客户端 | 重置属性（消耗重置石） | 否 | 缺道具返回 `1003`；道具系统缺失期间恒成功并打 WARN |
| `GetSeasonInfo` | 客户端、Season | 读赛季等级相关快照 | 是 | — |

**契约缺陷 C1（必须记录）**：`LevelUpRequest(steam_id, current_exp, add_exp)` 由客户端上报经验，等于把“加多少经验”的决定权交给客户端。目标态应改为 `AddExperience(steam_id, source, amount, biz_id)`，由服务端按来源查表分发经验，`biz_id` 做幂等。阶段 1 保留现有字段跑通链路，但**TowerClimb 不得把客户端上报值直接透传**（见 4.2）。

### 2.2 SkillSystemService（8002）

| RPC | 调用方 | 语义 | 幂等 | 失败语义 |
| --- | --- | --- | --- | --- |
| `GetPlayerSkills` | 客户端、TowerClimb、SkillResonance | 读技能库与装备状态 | 是 | 空库返回空数组 + `SUCCESS` |
| `EquipSkill` | 客户端 | 装备/卸下（`equip=false` 表示卸下） | 是（同槽位重复写结果一致） | 槽位未解锁 `2002`，技能不存在 `2001` |
| `UpgradeSkill` | 客户端 | 技能升级（消耗材料） | 否 | 材料不足返回 `FAILED` + 业务码（材料系统缺失期间为桩） |
| `UpdateProficiency` | 客户端（由战斗上报） | 累加熟练度 | 否 | 超过上限时**截断并返回成功**，不报错 |
| `GetSkillInfo` | 客户端、SkillResonance | 读技能静态配置 | 是 | 技能不存在 `2001` |

**依赖方向**：`SkillSystem → TowerClimb.GetTowerProgress`（熟练度上限受塔层进度约束）。反向禁止，避免循环依赖。为了减少调用，阶段 1 允许 SkillSystem 在启动时把塔层阈值读入内存（配置项），只在 `UpdateProficiency` 时按需查询一次。

### 2.3 TowerClimbService（8003）

| RPC | 调用方 | 语义 | 幂等 | 失败语义 |
| --- | --- | --- | --- | --- |
| `GetTowerProgress` | 客户端、SkillSystem、Season | 读当前/最高层、是否进行中 | 是 | 无记录时创建默认进度（1 层） |
| `GenerateFloor` | 客户端 | 生成楼层参数（类型/房间数/难度/怪物与道具 ID） | 是（同 `steam_id+floor_number` 结果可重现） | 楼层不连续 `3001` |
| `CompleteFloor` | 客户端 | 通关/失败结算，推进进度 | 否（需 `biz_id`） | 无进行中挑战 `3002`；重复调用不重复发奖（幂等键） |
| `SaveProgress` | 客户端 | 断点续爬存档 | 是 | 进度倒退时以较大值为准并打 WARN |
| `GetFloorReward` | 客户端 | 查询某层奖励配置 | 是 | — |

**契约缺陷 C2**：`CompleteFloor` 返回 `exp_gained/items_gained_count`，但没有把经验真正计入角色。目标态应在 TowerClimb 内部调用 `CharacterGrowth.AddExperience`，把 `biz_id = "floor:{steam_id}:{floor}:{ts}"` 传入。阶段 1 验收只要求“返回结算数值”，串联调用放在 M5 可选项（见实施计划）。

**契约缺陷 C3**：`GenerateFloorRequest.player_tags` 由客户端提供，可被伪造以影响掉落。目标态由服务端从 SkillSystem 取标签。阶段 1 保留字段但服务端仅用于难度微调，且记录“标签来源=客户端”的日志标记。

### 2.4 SkillResonanceService（8004）

| RPC | 调用方 | 语义 | 幂等 | 失败语义 |
| --- | --- | --- | --- | --- |
| `CheckResonance` | 客户端、TowerClimb（结算时校验） | 按标签+技能等级判定共鸣类型与加成 | 是（纯函数） | 不匹配返回 `SUCCESS` + `resonance_type=0` |
| `GetResonanceList` | 客户端 | 图鉴与解锁状态 | 是 | — |
| `GetResonanceBonus` | 客户端 | 汇总常驻加成 | 是 | — |

`CheckResonance` 是**纯计算**，不得写库；图鉴解锁由 `GetResonanceList` 之外的内部逻辑在首次命中时写入 `player_resonance`（当前 proto 缺“解锁”RPC，属可接受的隐式行为，需在实现注释中写明）。

### 2.5 SeasonService（8005）

| RPC | 调用方 | 语义 | 幂等 | 失败语义 |
| --- | --- | --- | --- | --- |
| `GetCurrentSeason` | 客户端、所有服务 | 当前赛季 ID/时间窗 | 是 | 无激活赛季返回 `SERVICE_UNAVAILABLE` |
| `GetSeasonTasks` | 客户端 | 赛季任务进度 | 是 | — |
| `CompleteTask` | 客户端 | 领取任务奖励 | 否（`task_id` 天然幂等键） | 未完成 `5002`；已领取视为成功 |
| `GetLeaderboard` | 客户端、Steam | 爬塔榜单 Top N | 是 | 无数据返回空数组 |

**契约缺陷 C4**：缺少赛季重置的 RPC（`ResetSeasonData(season_id)`），而概要设计要求“赛季结束批量重置巅峰等级”。阶段 1 不实现自动重置（手工脚本），但需要在 proto 中预留（见第六章演进清单）。

**契约缺陷 C5**：`GetLeaderboardRequest` 无参，无法区分榜单类型（层数榜/流派伤害榜/地区榜）。目标态增加 `leaderboard_type`、`region`、`limit`。

### 2.6 TradingService（8006）

| RPC | 调用方 | 语义 | 幂等 | 失败语义 |
| --- | --- | --- | --- | --- |
| `CreateListing` | 客户端 | 挂单 | 否（需幂等键） | 道具不可交易 `6002`、超上限 `6003` |
| `CancelListing` | 客户端 | 撤单（校验 seller 归属） | 是 | 挂单不存在/非本人 `6001` |
| `GetListings` | 客户端 | 浏览挂单（分页缺失，见 C6） | 是 | — |
| `PurchaseItem` | 客户端 | 购买并扣税 | 否（`listing_id` 为幂等键） | 已售出返回 `6001`；余额不足 `FAILED` |

**契约缺陷 C6**：`GetListingsRequest` 无分页/筛选（`item_id`、价格区间、排序），阶段 1 数据量小可接受，阶段 3 必须补。

**契约缺陷 C7**：`PurchaseItemRequest.price` 由客户端传入，存在改价风险。实现必须**忽略该字段**，以 `trade_listings.price` 为准，并在代码注释标注 `// price from request MUST be ignored`。

**契约缺陷 C8**：缺“我的挂单”查询与交易历史查询，客户端无法展示。

### 2.7 SteamService（8007）

| RPC | 调用方 | 语义 | 幂等 | 失败语义 |
| --- | --- | --- | --- | --- |
| `ValidateSession` | Gateway（阶段 2）、Trading | 校验 Steam 会话票据 | 是 | 无效 `7001`；Steam 不可达返回 `SERVICE_UNAVAILABLE`，调用方按“拒绝交易、允许只读”降级 |
| `UnlockAchievement` | TowerClimb、CharacterGrowth | 解锁成就 | 是（`steam_id+achievement_id` 唯一） | 重复解锁返回成功 |
| `UpdateLeaderboard` | Season、TowerClimb | 写榜单 | 是（同 key 覆盖） | — |
| `SyncCloudSave` | CharacterGrowth、TowerClimb | 写云存档 | 否（后写覆盖） | 超限 `7002` |

**外部依赖**：Steam Web API 调用必须有 3s 超时 + 最多 2 次退避重试；失败只记录，不阻塞主业务（成就/云存档允许最终一致）。`SyncCloudSave` 的 `save_data` 是唯一允许承载二进制/JSON 文本的字段。

### 2.8 AntiCheatService（8008）

| RPC | 调用方 | 语义 | 幂等 | 失败语义 |
| --- | --- | --- | --- | --- |
| `ReportPlayerAction` | TowerClimb、Trading、CharacterGrowth | 上报行为采样 | 是（短窗口聚合） | 失败只记日志，不影响业务 |
| `CheckPlayerStatus` | Gateway、Trading、TowerClimb | 查询是否可疑/封禁 | 是 | 查询失败按“不封禁”放行，并告警 |
| `ReportCheater` | 客户端 | 玩家举报 | 否 | 重复举报合并 |
| `GetViolationRecords` | 运营后台（阶段 4） | 违规记录 | 是 | — |

**关键约束**：AntiCheat 不得作为业务写路径的同步阻塞点。封禁生效方式为“调用方在关键操作前查一次 `CheckPlayerStatus`”，不做全局拦截器（阶段 1）。

## 三、调用关系矩阵

图例：`→` 表示发起方调用接收方；空白表示禁止直连。

| 调用方 \ 被调方 | CG | SS | TC | SR | Season | Trading | Steam | AC |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 客户端（阶段 1） | → | → | → | → | → | → | → | → |
| CharacterGrowth | — |  |  |  |  |  | → | → |
| SkillSystem |  | — | → | → |  |  |  |  |
| TowerClimb | → | → | — | → |  |  | → | → |
| SkillResonance |  | → |  | — |  |  |  |  |
| Season | → |  | → |  | — |  | → |  |
| Trading |  |  |  |  | → | — | → | → |
| Steam |  |  |  |  |  |  | — |  |
| AntiCheat |  |  |  |  |  |  |  | — |

- `CG`=角色成长，`SS`=技能体系，`TC`=爬塔，`SR`=共鸣，`AC`=反作弊。
- 该矩阵是**有向无环图**。新增调用必须更新本表；若引入环（如 TC↔SS），必须改为“由上层一次性取数后传入”，不得互相回调。
- 阶段 1 的 CMake 依赖必须与矩阵一致：`target_link_libraries(TowerClimbService PRIVATE CharacterGrowthProto AntiCheatProto SteamProto ...)`。链接了但矩阵中为空的，视为越界。

## 四、关键时序

### 4.1 登录与建档（阶段 1 简化版）

```
Client                 Steam(8007)            CharacterGrowth(8001)         MySQL/Redis
  |--ValidateSession----->|                          |                          |
  |<----valid/invalid-----|                          |                          |
  |--GetPlayerInfo--------------------------------->|                          |
  |                        |                         |--SELECT player_character->|
  |                        |                         |<--(空则INSERT默认值)------|
  |<----快照(等级/属性)-----------------------------|                          |
```

阶段 1 不做 Gateway，`ValidateSession` 由客户端直接调；服务端信任请求中的 `steam_id`（内网），此风险在第六章登记。

### 4.2 通关结算（目标态，M5 可选串联）

```
Client          TowerClimb(8003)      CharacterGrowth(8001)    AntiCheat(8008)   Steam(8007)
  |--CompleteFloor--->|                        |                    |               |
  |                   |--落库 player_tower_progress---------------->|               |
  |                   |--AddExperience(biz_id)--->|                |               |
  |                   |<----new_level-------------|                |               |
  |                   |--ReportPlayerAction-------------------------->|            |
  |                   |--UnlockAchievement(条件命中)---------------------------------->|
  |<--结算结果--------|                        |                    |               |
```

顺序原则：**先落库再通知**。通知失败只影响成就/统计，不影响玩家进度。

### 4.3 赛季重置（目标态，阶段 1 不实现）

```
Season 定时器触发
  ├─ SeasonService.ResetSeason(season_id)         // 自身：赛季状态、任务归档
  ├─ CharacterGrowth.ResetSeasonData(season_id)   // 巅峰等级/天赋点清零（RPC 待补 C4）
  ├─ TowerClimb.ResetSeasonProgress(season_id)    // 赛季层数清零（RPC 待补）
  └─ Steam.UpdateLeaderboard(season_archive)      // 归档榜单
```

编排规则：Season 只负责“发指令 + 记录进度”，各服务幂等处理；任一步失败可重跑。批量接口必须支持分批（`batch_size`、`offset`），禁止一次性全表 UPDATE。

### 4.4 交易购买

```
Client → Trading.PurchaseItem(listing_id, buyer_id)
           ├─ Redis SET NX lock:listing:{id}  (3s)
           ├─ SELECT trade_listings ... FOR UPDATE   (MySQL 事务)
           ├─ 计算税额 → INSERT trade_history → UPDATE status=1
           ├─ COMMIT，释放锁
           └─ 异步：AntiCheat.ReportPlayerAction(异常低价检测)
```

跨服务（扣买家货币、给卖家入账）在道具/货币服务缺失前**不做真扣减**，只写流水，标注 `TODO(G1)`。

## 五、客户端 ↔ 服务契约

| 项 | 约定 |
| --- | --- |
| 客户端依赖 | 仅 proto 生成的 C++ 类型（`Client/Source/EndlessTower/Private/Managers/NetworkManager.cpp`） |
| 连接管理 | 每个服务一条 `grpc::Channel`，懒建立，失败退避重连（1s→2s→4s，上限 30s） |
| 异步 | UE 中必须用 `grpc::CompletionQueue` 或异步 API，禁止在 GameThread 上做同步阻塞调用 |
| 超时 | 所有调用显式 `ClientContext::set_deadline`，读 3s、写 5s |
| proto 生成 | 客户端侧生成产物纳入构建（`.Build.cs` 增加包含路径），不手工复制 `.pb.h` |
| 版本 | 客户端与服务端 proto 必须同源同版本；发布构建记录 proto 的 git commit |

`NetworkManager` 现有 `GetPlayerInfo/LevelUp/AllocateAttribute/GetPlayerSkills` 等函数签名与 proto 字段基本对齐（`LevelUp` 仍带 `current_exp`/`add_exp`），阶段 1 不修改客户端逻辑，只作为契约核对清单。

## 六、契约缺口与演进清单

| ID | 缺口 | 影响 | 建议阶段 |
| --- | --- | --- | --- |
| C1 | `LevelUp` 由客户端上报经验 | 可刷经验 | 阶段 2 改为 `AddExperience(source, amount, biz_id)` |
| C2 | 通关经验未入账 | 玩法闭环断裂 | 阶段 1 M5（可选）/阶段 2 必做 |
| C3 | `player_tags` 客户端可伪造 | 掉落/难度可影响 | 阶段 2 服务端组装 |
| C4 | 缺赛季重置 RPC | 无法自动开新赛季 | 阶段 2 |
| C5 | 榜单接口无类型/分页 | 只能做单一榜单 | 阶段 2 |
| C6 | 挂单列表无分页/筛选 | 数据量大后不可用 | 阶段 3 |
| C7 | `PurchaseItem.price` 客户端可传 | 改价风险 | **阶段 1 实现时直接忽略** |
| C8 | 缺“我的挂单/交易历史” | 客户端功能缺失 | 阶段 2 |
| C9 | 缺 `Inventory/Item` 契约 | 交易与掉落无归属校验 | 需产品决策（见架构文档 4.3） |
| C10 | 无健康检查/反射 | 运维与调试成本高 | 阶段 1 启用 gRPC Health + Reflection |

## 七、proto 演进流程（防止“文档-代码-proto”三方漂移）

1. 改契约先改 `.proto`，PR 描述中必须写“兼容性影响”（新增字段=兼容，改字段类型/编号=不兼容）。
2. 不兼容变更必须新增 RPC 名或在 package 中升版本，禁止原地改语义。
3. `.proto` 变更后同步更新本文第二章对应表格与《数据模型与持久化策略》中受影响的表/字段。
4. CI 校验（阶段 1 可手工）：`protoc --descriptor_set_out` 生成 descriptor 并归档，用于对比历史版本。
5. 任何服务实现若与 proto 不一致（例如 impl 里出现 proto 未定义的字段名），以 proto 为准修代码，不得改 proto 迁就代码。
