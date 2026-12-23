# 《无尽之塔》Steam发布版 - 外观目录与编号规范

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.2 |
| 日期 | 2026-12-23 |
| 对应数据 | `Server/Config/cosmetic_catalog.json`（`content_version = 2`，**8 套 / 48 条**） |
| 唯一读取方 | `Server/Services/Cosmetic/src/CosmeticCatalog.cpp`（字段以其为准） |
| 边界 | 只定义目录数据与编号，不改代码、proto、表结构 |

---

## 1. 文件位置与读取规则

| 项 | 口径 |
| --- | --- |
| 路径 | `Server/Config/cosmetic_catalog.json`（与 `skill_variants.json`、`season_config.json` 同目录） |
| 查找顺序 | 显式路径 → 环境变量 `ENDLESS_TOWER_COSMETIC_CATALOG` → `Config/` / `../Config/` / `../../Config/` |
| 文件缺失或解析失败 | 只告警并返回**空目录**（`content_version=0`），**代码内不内置任何条目** |
| 目录是否落库 | **不落库**，MySQL 只存发放镜像与审计（`cosmetic_inventory` / `cosmetic_grant`） |

## 2. 格式（根 + 条目）

```json
{
  "content_version": 1,
  "cosmetics": [
    { "cosmetic_id": "cos_shop01_head", "itemdefid": 0, "name_key": "loc_cosmetic_shop01_head",
      "set_id": "set_shop_01", "rarity": 3, "tradable": true, "marketable": true }
  ]
}
```

| 字段 | 类型 | 上限 | 说明 |
| --- | --- | --- | --- |
| `content_version` | 无符号整数 | — | 整份目录的版本；**请求版本不匹配时 8006 返回 `-2`**，改动目录必须升版 |
| `cosmetic_id` | 字符串 | **64** | 全局唯一，被 `GrantCosmetic` 直接引用；超长整条被跳过 |
| `itemdefid` | 无符号整数 | — | **Steam 物品定义 ID**（对应表里的 `steam_item_id`）。**当前一律为 0**：Steam 侧尚无物品定义，不编造值 |
| `name_key` | 字符串 | **96** | 本地化 key，`loc_cosmetic_<setcode>_<part>`，与 UI 的 `loc_*` 规范一致 |
| `set_id` | 字符串 | — | 所属套装；同一套装各部位共用 |
| `rarity` | 无符号整数 | — | 稀有度档位，见 §4 |
| `tradable` / `marketable` | 布尔 | — | Steam 库存物品的"可交易 / 可上市场" |

> **字段名注意**：目录字段是 `itemdefid`（不是 `steam_item_id`）。`steam_item_id` 是数据库列名与 proto 字段名，两者是同一概念；目录侧**只写 `itemdefid`**，写错名字会被加载器忽略并默认为 0。

## 3. 编号规划

### 3.1 命名结构

```
cosmetic_id = cos_<setcode>_<part>
name_key    = loc_cosmetic_<setcode>_<part>
set_id      = set_<套装名>
```

| 段 | 取值 |
| --- | --- |
| `cos_` | 固定前缀（外观） |
| `<setcode>` | 5~8 字符套装短码：`shop01` / `ach01` / `ach02` / `ach03` / `ach04` / `ach05` / `season01` / `dlc01` |
| `<part>` | 部位代码（见 §3.2） |

### 3.2 部位代码（6 部位，每套固定 6 条）

| 部位代码 | 含义 |
| --- | --- |
| `head` | 头 |
| `chest` | 胸甲/上衣 |
| `hands` | 手 |
| `legs` | 腿 |
| `feet` | 足 |
| `weapon` | 武器（**纯外观**，不参与伤害计算） |

### 3.3 首发 2 套

| setcode | `set_id` | 套装主题 | 来源 | 稀有度 | 条目 |
| --- | --- | --- | --- | --- | --- |
| `shop01` | `set_shop_01` | 「晶铸」 | **塔晶商店**（300 塔晶/周限 1） | 3（紫） | `cos_shop01_head` ~ `cos_shop01_weapon`（6 条） |
| `ach01` | `set_ach_no_hit` | 「毫发无伤」 | **成就** K05 单场首领战无伤通关 | 4（金） | `cos_ach01_*`（6 条） |

### 3.4 延后 6 套（目录已预置，随对应内容上线才发放）

| setcode | `set_id` | 套装主题 | 来源 | 稀有度 | 上线依赖 |
| --- | --- | --- | --- | --- | --- |
| `ach02` | `set_ach_four_stand` | 「四人不退」 | **成就** K09 四人组队全员无死亡 | 4（金） | 4 人联机（已具备） |
| `ach03` | `set_ach_red_path` | 「赤炼」 | **成就** C04 获得首枚红石 | 5（红） | 碎片兑换与红石产出 |
| `ach04` | `set_ach_codex_full` | 「图鉴全满」 | **成就** C09 常驻图鉴 100% | 5（红） | 常驻图鉴条目齐备 |
| `ach05` | `set_ach_deep_water` | 「深水行者」 | **成就** S07 本赛季到达 200 层 | 5（红） | 赛季 1 开启 + 无限塔 200 层可达 |
| `season01` | `set_season_s01` | 「赛季 S1」 | **赛季奖励**（S03 收束之日，邮件发放） | 4（金） | 赛季 1 开启 |
| `dlc01` | `set_dlc_frost` | 「霜蚀」 | **DLC 01**（Steam 直接入库） | 5（红） | DLC 上线 |

> 预置的含义：**条目先存在，`itemdefid=0`，未上线前不发、不卖、不上架**。这样成就/赛季奖励在对应内容上线当天即可发放，不需要再改目录版本做紧急发版。

> **套数口径（已选定）**：任务文档 §5.5 / §13 的「成就外观 6 套 = K05、K09、C04、C09、S03、S07」按**补两套**收口——新增 `ach04`（C09 图鉴全满）、`ach05`（S07 深水行者）。目录合计 **8 套 / 48 条**（首发 2 + 延后 6），来源分布：塔晶商店 1 套（`shop01`）、成就 5 套（`ach01`=K05、`ach02`=K09、`ach03`=C04、`ach04`=C09、`ach05`=S07）、赛季 1 套（`season01`=S03）、DLC 1 套（`dlc01`）。C09 与 S07 均属最高难度档，稀有度定 5（红）。

## 4. 稀有度映射

| `rarity` | 档位 | 视觉 |
| --- | --- | --- |
| 1 | 白 / 普通 | 无光效 |
| 2 | 蓝 | 冷光 |
| 3 | 紫 | 紫光（本次 `shop01`） |
| 4 | 金 | 金光（`ach01`/`ach02`/`season01`） |
| 5 | 红 | 红光（`ach03`/`ach04`/`ach05`/`dlc01`） |

与塔之石品质档位（蓝/紫/金/红）一致；`rarity` 只影响展示边框与排序，**不影响任何数值**。

## 5. 流通口径

| 字段 | 值 | 理由 |
| --- | --- | --- |
| `tradable` | `true` | 外观允许玩家间交易（唯一的玩家间流通渠道 = Steam 市场） |
| `marketable` | `true` | 允许上 Steam 市场；游戏内**无**交易、无拍卖 |

DLC 套虽为 `true`，但 DLC 物品由 Steam 直接入库，不经过 8006 的 `GrantCosmetic`。

## 6. 新增条目怎么做（清单）

1. **定套装**：新套装先定 `setcode`（5~8 字符）与 `set_id`；同套装 6 部位一次性成套登记，不做"半套上线"。
2. **占编号**：按 `cos_<setcode>_<part>` 生成 6 个 `cosmetic_id`，检查**全局唯一**且 ≤64 字符；`name_key` 同名替换前缀为 `loc_cosmetic_`，≤96 字符。
3. **定稀有度与流通**：`rarity` 按 §4 选档；`tradable`/`marketable` 默认 `true`，若要限定必须在来源侧说明理由。
4. **`itemdefid` 先留 0**：Steam 后台建好物品定义后，**只回填数字**，不改 `cosmetic_id`（改了会让已发放记录指向不存在的条目）。
5. **升 `content_version`**：任何增删改都要 +1；老客户端拿不到新版本目录时按"本地兜底缓存"处理（8006 返回 `-2`）。
6. **同步本地化**：补齐 `loc_cosmetic_*` 六条文案（中英首发），否则界面显示 key 名。

**禁止**：修改已上线条目的 `cosmetic_id`、删除仍存在发放记录的条目、复用旧 `setcode` 做新套装。

## 7. 与 8006 现状的对应

| 项 | 现状 |
| --- | --- |
| 目录缺口（契约 §8-1） | **已补**：8 套 / 48 条、`content_version=2`，`GetCosmeticCatalog` 不再返回空列表 |
| `itemdefid=0`（§8-2/8-3） | 全部 48 条为 0，属"本地记账、Steam 侧无物品"中间态；接 SDK 后需按 §8-3 的补偿任务回填，**本目录不预先编造 ID** |
| 发放 | 塔晶商店与成就走 8006 `GrantCosmetic`；DLC 走 Steam 直接入库 |

## 修订记录

| 版本 | 日期 | 修订 |
| --- | --- | --- |
| v1.0 | 2026-12-23 | 初版：定义 `Server/Config/cosmetic_catalog.json` 的格式（根 `content_version` + `cosmetics[]`，字段以 `CosmeticCatalog.cpp` 为准）、编号规划（`cos_<setcode>_<part>` / `loc_cosmetic_*` / `set_*`）、6 部位与稀有度映射、首发 2 套（`shop01` 塔晶商店、`ach01` 成就）与延后 4 套（`ach02`/`ach03`/`season01`/`dlc01`）的预置口径、`itemdefid` 一律为 0 的约束、新增条目 6 步清单与三条禁止项 |
| v1.1 | 2026-12-23 | 补「待拍板（1 处）」：成就外观套数（任务文档 6 套）与本目录 4 套成就来源的差异，C09 / S07 暂无专属套装，给出两种收口方式 |
| v1.2 | 2026-12-23 | 套数收口为 **8 套**：新增 `ach04`（C09 图鉴全满）、`ach05`（S07 深水行者）各 6 部位，`content_version` 升至 **2**、共 48 条；§3.4 改为「已选定补两套」，删去待拍板说明，稀有度与 §7 计数同步 |