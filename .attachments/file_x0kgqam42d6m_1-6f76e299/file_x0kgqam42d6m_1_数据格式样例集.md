
---

# 数据格式样例集

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.0 |
| 日期 | 2026-12-21 |
| 状态 | 已评审 |
| 文档类型 | 契约（样例） |
| 样例目录 | `D:/UE5/设计文档/Samples/` |
| 配套文档 | 《接口文档》v1.0（§4 manifest schema、§5 导出资产契约） |

---

## 0. 用途

样例文件是**契约的可执行副本**。实现者照着样例写解析器与写出器；测试直接拿样例做往返测试；任何对格式的疑问以样例为准。

**规则**：接口文档定义"应该长什么样"，本文档的样例定义"实际长什么样"。两者冲突时以样例为准，并同步修正接口文档。

---

## 1. 样例文件清单

| 文件 | 类型 | 内容 | 用途 |
| --- | --- | --- | --- |
| `Samples/manifest_tower_floor.json` | manifest | 霜噬之塔，含主线层与支线层各一 | 塔层解析器往返测试、MAN-008 |
| `Samples/manifest_open_world.json` | manifest | 大地图分支，含两个塔入口 | 分支解析器测试 |
| `Samples/vectors.geojson` | GeoJSON | 道路 / 河流 / 湖泊 / 边界四类要素 | 矢量解析与拓扑校验 |
| `Samples/symbol_index.json` | 符号索引 | 6 个 POI + 4 个装饰元素 | 地图交互数据契约 |

四个文件均已通过 JSON 解析校验，可直接作为测试夹具。

---

## 2. 样例 A：tower_floor manifest

见 `Samples/manifest_tower_floor.json`。结构与《接口文档》§4 一致。

### 2.1 顶层段

| 段 | 样例内容 | 说明 |
| --- | --- | --- |
| `schema` | `"mapgen/1.0"` | 固定值，读取器据此分派 |
| `kind` | `"tower_floor"` | 决定 `tower` 与 `floors` 是否必填 |
| `theme` | frostbite v3 + sha256 + spec_path | sha256 用于校验主题未被改动 |
| `tower` | 塔 id、种子、层数、branch_plan、overrides | `branch_plan` 描述支线结构 |
| `floors` | 数组，两条记录（主线 F1、支线 F4v） | 每层自带 seed 与有效参数 |
| `meta` | z_scale、grid_resolution_m、asset_root、coordinate_space | 全局元信息 |

### 2.2 层记录的关键点

| 字段 | 样例值（F1） | 要点 |
| --- | --- | --- |
| `floor_seed` | 104827361 | **必须**等于由 `tower_seed` + `floor_index` + `branch_id` 派生的值，否则读取器报错 |
| `depth_ratio` | 0.0 | 支线层继承父层深度（样例 F4v = 0.333 与父层 F4 相同） |
| `morpheme_plan` | 圆厅 1 / 直廊 2 / 折廊 1 | **逐层抽取结果**，与 `effective_params.morphology.morpheme_weights`（主题级固定）区分开 |
| `effective_params` | 九组完整参数 | **复现该层的真正依据**，不是主题 spec 的副本 |
| `entrance` / `exit` | 塔局部 2D 坐标 + 朝向 | 支线层的出入口可同点不同向（竖井单向） |
| `monsters[]` | 8 条（F1） | 带 `clearance_m`（到最近墙的距离） |
| `vegetation[]` | 5 条（F1） | 带 `scale`，**无碰撞** |
| `coverage_report` | max_uncovered_m2 = 0.0 | 必须为 0，否则该层不可用 |
| `issues` | `[]` | 空数组表示门禁全过；有 blocking 级则该层不可用 |
| `sha256` | 64 位 hex | 该层记录的哈希，用于增量重生成时判定是否失效 |

---

## 3. 样例 B：open_world manifest

见 `Samples/manifest_open_world.json`。

与样例 A 的差异：

| 段 | 塔层 | 大地图 |
| --- | --- | --- |
| `tower` | 必填 | `null` |
| `floors` | 必填 | 空数组 |
| `world` | 无 | 必填：范围、高度图、地形材质集、权重图、**tower_entrances**、道路与水体矢量 |
| `meta.coordinate_space` | `tower_local_2d` | `world_enu` |

**tower_entrances 的字段**（塔入口是本分支的关键产物）：

| 字段 | 说明 |
| --- | --- |
| `id` / `tower_id` / `theme_id` | 入口标识、所属塔、该塔的主题 |
| `world` | 世界 ENU 坐标 |
| `yaw_deg` | 塔门朝向（度，0 = +X） |
| `radius_m` / `height_m` | 塔身半径与高度 |
| `clearing_radius_m` | 门前净空半径 |
| `base_slope_deg` | 塔基处坡度，门禁要求 < 15° |
| `symbol_uv` | 在地图贴图上的符号位置 |
| `symbol_type` | 符号类型，决定用哪枚图标 |

---

## 4. 样例 C：GeoJSON 矢量

见 `Samples/vectors.geojson`。

| 项 | 约定 |
| --- | --- |
| 顶层 | `FeatureCollection`，含 `crs` 声明 |
| 要素类型 | LineString（道路 / 河流 / 边界）、Polygon（湖泊） |
| `properties.layer` | `roads` / `water` / `boundaries` |
| `properties.class` | 道路等级：main / secondary / path |
| `properties.width_m` | 线宽（米） |
| `properties.bridge` | 是否跨河需要桥接 |
| `properties.level` | 水系的水位层级 |
| 坐标精度 | 保留 4 位小数（样例为世界坐标，米级精度足够） |

**约束**：解析后必须通过拓扑校验——自交数为 0、环全部闭合、MultiPolygon 的分量互不重叠。

---

## 5. 样例 D：符号索引

见 `Samples/symbol_index.json`。

| 段 | 说明 |
| --- | --- |
| `projection` | `local_tangent_plane` |
| `center` | 投影中心的世界 ENU 坐标 |
| `map_extent_m` | 地图覆盖的世界跨度（米） |
| `paper` | 纸张物理尺寸与比例尺分母 |
| `texture_size` | 地图贴图边长（4096） |
| `symbols[]` | POI：id / type / name / name_en / uv / world / importance |
| `decorations[]` | 装饰元素：type / uv / radius_uv 或 size_uv |

**一致性约定**：

- `uv` 与 `world` 必须同时存在，二者由同一投影公式换算得到，偏差应 < 0.5 px（4096² 下）
- `importance` 决定符号的视觉权重与是否在缩小时隐藏
- 地物符号的 `type` 必须能在符号库中找到对应图标；找不到即为数据错误

---

## 6. 边界值约定

| 字段 | 最小 | 典型 | 最大 | 越界后果 |
| --- | --- | --- | --- | --- |
| `depth_ratio` | 0.0 | — | 1.0 | 越界则关键帧外推，参数无定义 |
| `edge_freedom` | 0.0 | 0.15 | 0.40 | > 0.40 洞腔会吃掉房间 |
| `erosion_bias` | 0.0 | 0.22 | 0.35 | > 0.35 厅堂被吃穿 |
| `corridor_width_min` | 1.8 | 3.0 | 6.0 | < 1.8 玩家卡死 |
| `room_min_radius` | 1.5 | 2.5 | 8.0 | 过小则无法布怪 |
| `loop_bias` | 0.0 | 0.50 | 1.0 | — |
| `coverage_radius` | 4.0 | 6.0 | 8.0 | 过小则覆盖难达成 |
| `density_base` | 0.30 | 0.45 | 0.60 | 过低则"每处都有怪"难成立 |
| `light_intensity` | 0.0 | 0.40 | 1.0 | 0 则全黑，看不见符号 |
| `fog_density` | 0.0 | 0.20 | 0.60 | > 0.6 视野不可用 |
| `light_temperature` | 2000 | 4000 | 9000 | — |
| `primary` 的 S | 0.0 | 0.15 | 0.25 | > 0.25 失去古地图质感 |
| `z_scale` | 30 | 100 | 200 | 与导入 UE 的实际值不符会导致地形缩放错误 |
| `grid_resolution_m` | 0.1 | 0.2 | 0.5 | > 0.5 时洞腔细节明显不足 |
| `floor_index` | 0 | — | — | 与 `tower.floor_count` 一致 |
| 坐标精度 | — | 4 位小数 | 6 位小数 | 超过 6 位会在导入时抖动 |

---

## 7. 二进制资产约定

| 资产 | 格式 | 位深 | 色彩空间 | 备注 |
| --- | --- | --- | --- | --- |
| 高度图 | PNG 灰度 | 16 | 线性 | `height = (value − 32768) / 128`；分辨率 2017 / 4033 / 8129 |
| 权重图 | PNG 灰度 | 8 | 线性 | 与高度图**同分辨率**；0 = 无该地类，255 = 完全覆盖 |
| 羊皮纸底 | PNG RGB | 8 | sRGB | 可平铺；接缝 ratio ≤ 1.05 |
| 法线 | PNG RGB | 8 | 线性 | DirectX 约定（绿通道为 DirectX 方向） |
| 粗糙度 | PNG 灰度 | 8 | 线性 | 0.75~0.95 |
| 符号层 | PNG RGBA | 8 | sRGB | Alpha 为符号遮罩 |
| 墨线层 | PNG RGBA | 8 | sRGB | Alpha 为墨线强度 |

---

## 8. 校验方法

| 检查 | 方法 | 期望 |
| --- | --- | --- |
| JSON 合法性 | 标准解析 | 全部通过 |
| manifest 往返 | 读入 → 规范化序列化 → 再读入 | 字段完全相等，sha256 不变 |
| floor_seed 一致性 | 由 tower_seed 重新派生并比对 | 全部相等 |
| 拓扑 | 矢量解析后检查自交与闭合 | 自交 0，环全闭合 |
| uv↔world 一致性 | 按投影公式换算 | 偏差 < 0.5 px |
| 覆盖率 | 读取 `coverage_report` | `max_uncovered_m2 == 0` |
| 门禁 | 读取 `issues` | 无 blocking |

**样例即测试**：把四个样例文件接入测试集后，MAN-008 与 EXP-001~005 直接引用它们做断言。

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：四份样例文件、逐段说明、边界值约定表、二进制资产约定、校验方法 | — |
