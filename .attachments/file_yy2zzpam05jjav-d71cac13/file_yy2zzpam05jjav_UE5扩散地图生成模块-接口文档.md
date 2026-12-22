
---

# UE5 扩散地图生成模块 · 接口文档

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.0 |
| 日期 | 2026-12-21 |
| 状态 | 已评审 |
| 文档类型 | 接口契约 |
| 配套文档 | 《落码前置确认清单》v1.3（决策来源）、《UE5 扩散地图生成模块 · 实现文档》v1.2（实现细节）、《UE5 扩散地图生成模块设计方案》v1.3（总体架构） |

---

## 0. 本文档的定位与约束

本文档只定义**契约**：模块边界、方法签名、数据结构、文件格式、UE 侧消费方式。具体算法步骤与实现细节见《实现文档》。

### 0.1 三条贯穿全文的硬约束

| # | 约束 | 来源 |
| --- | --- | --- |
| C-1 | **几何唯一真相源在 Python 侧。** 多边形的布尔运算、拓扑修复、偏移只在 core 包中发生一次，UE 侧不重新计算几何 | 决策 B2 |
| C-2 | **core 包零 UE 依赖，且可在 UE 内置 Python 中运行。** core 不得 import 任何 unreal 模块，不得依赖宿主独有的运行时能力 | 派生决策 D-01 / D-07 |
| C-3 | **所有随机必须来自 Rng 对象。** 禁止使用全局随机、时间戳、进程 id、字典或集合的遍历顺序作为随机源 | 派生决策 D-05（运行时需逐位可复现） |

### 0.2 稳定性分级

| 级别 | 含义 | 变更策略 |
| --- | --- | --- |
| **S** 稳定 | 跨版本不变，其他模块可安全依赖 | 破坏性变更需升大版本并提供迁移 |
| **E** 演进 | 可能在小版本内调整 | 需在变更日志记录 |
| **X** 实验 | 仅本模块内部使用，不承诺对外 | 可自由变更 |

本文档标注为 S 的接口，是模块间的正式契约。

---

## 1. 分层与模块清单

~~~
mapgen/                        # 可安装 Python 包
├── core/                      # C-2：零 UE 依赖，离线与运行时共用
│   ├── rng.py                 # 种子派生与随机封装
│   ├── errors.py              # 异常层次
│   ├── manifest.py            # manifest 读写与校验
│   ├── geometry.py            # 多边形值对象与几何算子
│   ├── morphemes.py           # 语素库
│   ├── planefield.py          # 塔层通行域生成
│   ├── geodesy.py             # 测地距离场
│   ├── populators.py          # 怪物覆盖布点、植被布点
│   ├── theme.py               # 主题 spec、深度曲线、有效参数
│   ├── gates.py               # 质量门禁
│   ├── vectorize.py           # 矢量化与拓扑修复
│   └── export.py              # 资产导出
├── ue_bridge/                 # 仅在 UE 内置 Python 中运行
│   ├── __init__.py
│   ├── runtime.py             # 运行时生成入口
│   ├── scene.py               # 场景装配（Floor / 墙 / Foliage / Spawner）
│   └── editor.py              # 编辑器扩展（导入、批量、Commandlet）
├── assets/                    # 语素、符号、材质配置等静态资源
└── tools/                     # 离线 CLI 工具
~~~

| 模块 | 职责 | 依赖 core | 依赖 UE |
| --- | --- | --- | --- |
| core.* | 全部生成逻辑与数据契约 | — | 否 |
| ue_bridge.runtime | 运行时生成塔层 | 是 | 是 |
| ue_bridge.scene | 把生成结果装配为 UE 资产 | 是 | 是 |
| ue_bridge.editor | 编辑器侧的导入与批量任务 | 是 | 是 |
| tools | 离线 CLI：出层、出图、出报告 | 是 | 否 |

---

## 2. 公共约定

### 2.1 坐标与单位

| 项 | 约定 |
| --- | --- |
| 平面坐标 | 右手二维，X 向东，Y 向北，单位**米** |
| 楼层局部坐标 | 每层以「塔局部 2D 坐标系」表达，层 n 的出口与层 n+1 的入口在同一坐标系下对齐 |
| 世界坐标 | 由塔实例变换把局部坐标映射到 UE 世界；core 不感知世界坐标 |
| 高度 | 塔层为**恒定平面**，core 不产生高度场；大地图分支的高度为独立子系统 |
| 网格 | 洞腔场工作网格，原点在网格左下角，格心与角点两套索引需显式区分 |
| 角度 | 内部用弧度；仅在朝向字段使用度（0~360，0 = +X 方向） |

### 2.2 多边形表示

~~~
Ring      = list[(float, float)]        # 点序列，不闭合（首尾不重复），最少 3 点
Polygon   = { "outer": Ring, "holes": list[Ring] }
Shape     = list[Polygon]                # 同一连通域的多边形集合
~~~

| 约定 | 说明 |
| --- | --- |
| 环不闭合 | 与 GeoJSON 约定一致；导出时补闭合首点 |
| 环方向 | 外环逆时针为正，孔洞顺时针为正；输出时统一重定向 |
| 孔洞归属 | 孔洞必须完全落在其外环内，否则视为非法（由 clean 修正） |
| 空多边形 | 一律用空列表表示，不用 None |
| 退化环 | 面积小于 epsilon 的环直接丢弃 |

### 2.3 容差

| 常量 | 默认 | 用途 |
| --- | --- | --- |
| `EPS_GEOM` | 1e-6 m | 几何布尔运算的拓扑容差 |
| `EPS_AREA` | 1e-4 m² | 面积退化判定 |
| `EPS_DISCRETE` | 1e-3 m | 离散化 / 量化容差（栅格化、等值线提取） |
| `NET_WIDTH_MARGIN` | 0.5 m | 门禁判定时的余量（见《实现文档》覆盖验证） |

所有几何算子接受显式的 `tolerance` 参数，默认取上表对应值；**不允许在算子内部硬编码容差**。

### 2.4 错误处理

~~~
MapGenError                (基类)
├── ConfigError            配置或 spec 非法，字段缺失或类型不符
├── ThemeError             主题 spec 无法解析或不变量冲突
├── GeometryError          几何运算失败或结果非法
│   └── TopologyError      拓扑不可修复
├── ValidationError        门禁阻断级失败
├── ExportError            资产导出失败
└── RuntimeBudgetError     超出运行时预算（耗时 / 内存）
~~~

约定：

- 算子层抛异常，**不返回 None 表示失败**
- 门禁返回 `list[Issue]`，不抛异常；判定是否阻断由调用方决定
- 所有异常携带结构化上下文（模块、阶段、相关 ID），便于日志聚合

### 2.5 版本

| 项 | 约定 |
| --- | --- |
| 包版本 | 语义化版本；core 的公开 API 破坏性变更需升大版本 |
| manifest schema | 独立版本号字符串，如 `"schema": "mapgen/1.0"` |
| 资产格式版本 | 每个导出格式自带版本字段，读取器须支持前一个次版本 |
| 向后兼容 | manifest 读取器须容忍未知字段（忽略而非报错），以便扩展 |

---

## 3. core 包的公开接口

### 3.1 rng — 随机与种子派生（S）

~~~
class Rng:
    def __init__(self, seed: int) -> None
    def derive(self, *labels: str | int) -> "Rng"
        """从当前种子派生一条命名子流。相同 (seed, labels) 必得相同序列。"""
    def fork(self, index: int) -> "Rng"
        """从当前种子派生第 index 条匿名子流，用于批量的第 i 个候选项。"""
    def uniform(self, lo: float, hi: float) -> float
    def randint(self, lo: int, hi: int) -> int          # 闭区间
    def choice(self, seq: Sequence[T]) -> T
    def weighted_choice(self, weights: Mapping[T, float]) -> T
    def shuffled(self, seq: Sequence[T]) -> list[T]
    def gaussian(self, mu: float = 0.0, sigma: float = 1.0) -> float
    def unit_disk(self) -> tuple[float, float]
~~~

| 约束 | 说明 |
| --- | --- |
| 派生必须是纯函数 | 不改变父 Rng 的状态 |
| 标签顺序敏感 | `derive("a","b")` 与 `derive("b","a")` 必得不同流 |
| 无全局状态 | 禁止 `random` 模块、禁止时间源 |

种子派生链的规范形式（实现文档会引用）：

~~~
tower_seed = Rng(theme_id_hash ^ tower_index_hash).int64()
floor_seed = Rng(tower_seed).derive("floor", floor_index, branch_id).int64()
~~~

### 3.2 geometry — 多边形与算子（S）

~~~
class Ring / Polygon / Shape            # 值对象，见 §2.2
class BBox:
    min_x: float; min_y: float; max_x: float; max_y: float

class GeometryOps:
    def union(shapes: Shape, *, tolerance: float = EPS_GEOM) -> Shape
    def difference(base: Shape, cutters: Shape, *, tolerance: float = EPS_GEOM) -> Shape
    def intersection(a: Shape, b: Shape, *, tolerance: float = EPS_GEOM) -> Shape
    def buffer(shape: Shape, distance: float, *, tolerance = EPS_GEOM) -> Shape
        """distance 为正时外扩，为负时内缩。"""
    def clean(shape: Shape, *, tolerance = EPS_GEOM) -> Shape
        """自交消除、环闭合校验、孔洞合法化、退化环丢弃。"""
    def simplify(shape: Shape, tolerance: float) -> Shape
    def components(shape: Shape) -> list[Shape]
    def area(shape: Shape) -> float
    def perimeter(shape: Shape) -> float
    def centroid(shape: Shape) -> tuple[float, float]
    def bbox(shape: Shape) -> BBox
    def is_empty(shape: Shape) -> bool
    def contains(shape: Shape, point: tuple[float, float]) -> bool
    def nearest_point(shape: Shape, point) -> tuple[float, float]
~~~

**关键约定**：所有算子返回**新的** Shape，不修改入参；结果按「外环面积降序」排序，保证同一输入的输出逐位一致。

### 3.3 manifest（S）

~~~
class Manifest:
    schema: str                     # "mapgen/1.0"
    kind: str                       # "open_world" | "tower_floor"
    theme: ThemeRef
    tower: TowerRef | None
    floors: list[FloorRecord]
    meta: dict

    @classmethod
    def create(cls, kind: str) -> "Manifest"
    @classmethod
    def load(cls, path: str | Path) -> "Manifest"
    def save(self, path: str | Path, *, indent: int | None = 2) -> None
    def validate(self) -> list[Issue]
    def canonical_json(self) -> str
    def sha256(self) -> str
~~~

§5 给出 schema 的完整定义。

### 3.4 theme（S）

~~~
class ThemeSpec:
    @classmethod
    def load(cls, path: str | Path) -> "ThemeSpec"
    def to_dict(self) -> dict
    def effective_params(self, depth_ratio: float, rng: Rng) -> "EffectiveParams"
        """合成该深度处的生效参数：主题基准 ⊕ 深度曲线 ⊕ 抖动。"""
    def validate(self) -> list[Issue]
    def check_invariants(self, params: "EffectiveParams") -> list[Issue]

class EffectiveParams:
    morphology: dict
    construction: dict
    palette: dict
    ecology: dict
    content: dict
    diffusion: dict
~~~

| 约定 | 说明 |
| --- | --- |
| effective_params 必须是纯函数 | 相同 (spec, depth_ratio, seed) 必得相同结果 |
| 抖动幅度受 jitter_scale 约束 | 每字段可单独关闭抖动 |
| fixed 类字段不随深度变化 | 由 curve_rules 指定 |

### 3.5 morphemes（S）

~~~
class Morpheme:
    id: str
    kind: str                       # room | corridor | junction | special
    prototype: str                  # circle | ellipse | rect | cross | octagon | band | ring | irregular
    base_size: tuple[float, float]  # 米
    min_variants: int

class MorphemeLibrary:
    @classmethod
    def load(cls, path: str | Path) -> "MorphemeLibrary"
    def get(self, morpheme_id: str) -> Morpheme
    def sample(self, rng: Rng, weights: Mapping[str, float], budget: int) -> dict[str, int]
        """按权重与预算抽取本层使用的语素及各自数量。"""
~~~

### 3.6 planefield — 塔层通行域生成（S）

~~~
class FloorPlanRequest:
    tower_id: str
    floor_index: int
    branch_id: str
    depth_ratio: float
    area_target_m2: float
    seed: int

class FloorPlan:
    walkable: Shape                 # 通行域
    wall_band: Shape                # 墙带（由通行域外扩得到）
    morpheme_plan: dict[str, int]
    entrance: PlanPoint
    exit: PlanPoint
    metrics: PlanMetrics
    issues: list[Issue]

class PlanPoint:
    x: float; y: float; yaw_deg: float

class PlanMetrics:
    area_m2: float
    perimeter_m: float
    component_count: int
    min_net_width_m: float
    complexity: float
    loop_count: int

class PlanefieldGenerator:
    def __init__(self, library: MorphemeLibrary, *, grid_resolution_m: float = 0.2,
                 max_repair_rounds: int = 8, net_width_min_m: float = 3.0,
                 door_width_min_m: float = 1.8, room_min_radius_m: float = 2.5)
    def generate(self, request: FloorPlanRequest, theme: ThemeSpec, rng: Rng) -> FloorPlan
    def validate(self, plan: FloorPlan) -> list[Issue]
~~~

| 约定 | 说明 |
| --- | --- |
| generate 必须内部完成验证修补循环 | 达到 max_repair_rounds 仍不通过则返回带 blocking issue 的 plan，不抛异常 |
| 输出必须逐位可复现 | 同 (request, theme, seed) 必得完全相同的几何 |
| 失败信息必须完整 | issues 中必须包含每个失败项的 code 与定位信息 |

### 3.7 geodesy — 测地距离场（E）

~~~
class Grid:
    origin: tuple[float, float]     # 左下角
    cell_size: float                # 米
    width: int; height: int
    def to_world(self, ix: int, iy: int) -> tuple[float, float]
    def to_grid(self, x: float, y: float) -> tuple[int, int]

class GeodesicField:
    def distance_at(self, x: float, y: float) -> float
    def as_grid(self) -> list[list[float]]

def build_geodesic_field(grid: Grid, walkable: GridMask, sources: list[tuple[float, float]]) -> GeodesicField
~~~

### 3.8 populators — 布点（S）

~~~
class MonsterPoint:
    x: float; y: float
    monster_id: str
    clearance_m: float              # 到最近墙的距离，用于避让贴墙

class CoverageReport:
    max_uncovered_m2: float
    min_coverage_radius_m: float    # 实测的最小可达覆盖半径
    uncovered_regions: list[BBox]
    wall_hugging: int               # 贴墙的怪物数，应为 0

class MonsterPlacer:
    def place(self, grid: Grid, walkable: GridMask, entrances: list[tuple[float, float]],
              density_field: DensityField, coverage_radius_m: float,
              clearance_min_m: float, rng: Rng) -> tuple[list[MonsterPoint], CoverageReport]

class VegetationPlacer:
    def place(self, grid: Grid, walkable: GridMask, coverage_field: DensityField,
              type_weights: Mapping[str, float], rng: Rng) -> list[VegPoint]
~~~

**关键约定**：`MonsterPlacer.place` 返回的 report 中 `max_uncovered_m2` 必须为 0，否则调用方应视为失败。

### 3.9 gates — 质量门禁（S）

~~~
class Issue:
    code: str
    severity: str                   # "blocking" | "warning"
    message: str
    subject: str                    # 出问题的对象 ID
    detail: dict                    # 定位与度量值

class Gate:
    code: str
    def check(self, subject: Any) -> list[Issue]

class ConnectivityGate(Gate)          # 通行域连通性
class CoverageGate(Gate)              # 怪物覆盖完整性
class NetWidthGate(Gate)              # 最小净宽
class BoundaryClosureGate(Gate)       # 边界闭合与孔洞合法
class ThemeConsistencyGate(Gate)      # 单层主题一致性
class InterFloorThemeGate(Gate)       # 跨层主题一致性
class SeamGate(Gate)                  # 贴图接缝
class InterFloorAlignmentGate(Gate)   # 层间出口与入口对齐
~~~

门禁不抛异常；阻断与否由调用方根据 `severity` 决定。

### 3.10 vectorize — 矢量化（E）

~~~
class VectorLayer:
    name: str
    geometry: list[dict]            # GeoJSON Feature 的几何
    properties: dict                # 附加属性（class / width / bridge 等）

def vectorize(raster: GridMask, classes: Mapping[int, str], *,
              min_area_m2: float, simplify_tolerance_m: float) -> list[VectorLayer]
def repair_topology(layers: list[VectorLayer], *, snap_tolerance_m: float) -> list[VectorLayer]
~~~

### 3.11 export — 资产导出（S）

~~~
class AssetExporter:
    def export_heightmap(self, grid: Grid, values: list[float], path: Path, *,
                         z_scale: int = 100, bit_depth: int = 16) -> ExportResult
    def export_weightmap(self, grid: Grid, layers: Mapping[str, list[float]],
                         path: Path, *, bit_depth: int = 8) -> ExportResult
    def export_texture(self, image: PixelBuffer, path: Path, *,
                       srgb: bool, compression: str) -> ExportResult
    def export_vectors(self, layers: list[VectorLayer], path: Path) -> ExportResult
    def export_symbol_index(self, symbols: list[SymbolRecord], path: Path) -> ExportResult
~~~

`ExportResult` 至少包含：写入路径、字节数、校验和、格式版本。


---

## 4. manifest schema v1

manifest 是生成与消费之间**唯一的结构化契约**。三条文档里的片段已在此合并并冻结。

~~~jsonc
{
  "schema": "mapgen/1.0",
  "kind": "tower_floor",
  "generated_at": "2026-12-21T12:00:00Z",
  "generator": { "name": "mapgen", "version": "1.0.0" },

  "theme": {
    "id": "frostbite",
    "version": 3,
    "sha256": "…",
    "spec_path": "themes/frostbite.v3.json"
  },

  "tower": {
    "tower_id": "T_FROST_01",
    "tower_seed": 91827364,
    "theme_id": "frostbite",
    "floor_count": 10,
    "branch_plan": [
      { "branch_id": "f4_vault", "parent_floor": 4, "kind": "treasure",
        "depth_ratio": 0.333, "area_scale": 0.147 }
    ],
    "overrides": { "morphology.loop_bias": 0.85 }
  },

  "floors": [
    {
      "floor_index": 1,
      "branch_id": "main",
      "floor_seed": 104827361,
      "depth_ratio": 0.0,
      "area_m2": 1800.0,
      "morpheme_plan": { "圆厅": 1, "直廊": 2, "折廊": 1 },
      "entrance": { "x": 0.0, "y": 0.0, "yaw_deg": 0.0 },
      "exit": { "x": 42.5, "y": 18.2, "yaw_deg": 118.0 },
      "effective_params": { "morphology": {}, "palette": {}, "…": "见 §3.4" },
      "monsters": [ { "x": 12.3, "y": -4.1, "monster_id": "frost_shambler", "clearance_m": 1.8 } ],
      "vegetation": [ { "x": 8.2, "y": 3.0, "type": "冰晶簇", "scale": 0.9 } ],
      "coverage_report": {
        "max_uncovered_m2": 0.0,
        "min_coverage_radius_m": 5.4,
        "wall_hugging": 0
      },
      "issues": [],
      "assets": {
        "heightmap": "Data/KT_0127/KT_0127_height_4033.png",
        "weightmaps": { "terrain": "Data/KT_0127/KT_0127_weight_terrain_4033.png" },
        "textures": { "parchment_base": "Textures/T_Parchment_Base.png" },
        "vectors": "Data/KT_0127/roads.geojson",
        "symbol_index": "Data/KT_0127/symbols.json"
      },
      "sha256": "…"
    }
  ],

  "meta": {}
}
~~~

### 4.1 字段约定

| 字段 | 必填 | 说明 |
| --- | --- | --- |
| `schema` | 是 | 固定 `"mapgen/1.0"`；读取器按此分派解析器 |
| `kind` | 是 | `open_world` 或 `tower_floor`，决定后续段的必填性 |
| `theme.sha256` | 是 | 主题 spec 哈希；与磁盘不一致时门禁报警 |
| `tower.tower_seed` | 塔层必填 | 塔级种子，所有层种子由它派生 |
| `floors[].floor_seed` | 是 | 层种子；必须等于由 tower_seed 派生的值，否则视为篡改 |
| `floors[].effective_params` | 是 | 该层实际生效的主题参数；**复现该层的真正依据** |
| `floors[].coverage_report.max_uncovered_m2` | 是 | 必须为 0，否则该层不可用 |
| `floors[].issues` | 是 | 该层的门禁结果；存在 blocking 级则该层不可用 |
| `floors[].sha256` | 是 | 该层记录的哈希，用于增量重生成时判定是否失效 |

### 4.2 读取器的容错约定

- 未知字段：**忽略**，不报错
- 缺失的可选字段：按文档默认值填充
- 缺失的必填字段：抛 `ConfigError`
- `floors[].floor_seed` 与派生值不符：抛 `ConfigError`（确定性校验）

---

## 5. 导出资产契约

### 5.1 目录与命名

~~~
<AssetRoot>/
├── Data/<RegionId>/
│   ├── <RegionId>_height_<res>.png          # 16-bit 灰度，高度图
│   ├── <RegionId>_weight_<Layer>_<res>.png  # 8-bit 灰度，权重图
│   ├── <RegionId>_vectors.geojson
│   ├── <RegionId>_symbols.json
│   └── <RegionId>_manifest.json
├── Textures/
│   ├── T_Parchment_Base.png                 # 可平铺
│   ├── T_Parchment_Normal.png
│   ├── T_Parchment_Rough.png
│   ├── T_InkWash.png
│   ├── T_Map_Symbols_<RegionId>.png
│   └── T_Map_Ink_<RegionId>.png
└── Themes/<themeId>.v<version>.json
~~~

命名规则：

| 段 | 规则 | 示例 |
| --- | --- | --- |
| RegionId | 大区码 + 序号，全项目唯一 | `KT_0127` |
| Layer | 地类名，与母材质图层槽名一致 | `terrain` / `water` / `rock` / `snow` |
| res | 高度图顶点分辨率 | `4033` |
| 风格 | 主题 id 小写下划线 | `hand_ink_parchment` |

### 5.2 高度图

| 项 | 契约 |
| --- | --- |
| 格式 | PNG，16-bit 灰度，单通道 |
| 分辨率 | 2017 / 4033 / 8129（2^n − 1），与 Landscape 顶点网格一致 |
| 值映射 | `height = (value − 32768) / 128`，落在 [−256, +255.5] |
| Z Scale | 由 manifest 的 `meta.z_scale` 携带，默认 100 |
| 色彩空间 | 线性，不得标记 sRGB |

### 5.3 权重图

| 项 | 契约 |
| --- | --- |
| 格式 | PNG，8-bit 灰度，单通道 |
| 分辨率 | **必须与高度图完全一致** |
| 语义 | 0 = 无该地类，255 = 完全覆盖 |
| 命名 | 图层名必须与母材质中的图层槽名一致 |

### 5.4 贴图

| 类别 | 格式 | 色彩空间 | 压缩 |
| --- | --- | --- | --- |
| Base Color | PNG | sRGB | BC7 |
| Normal | PNG | 线性 | Normalmap（BC5），DirectX 约定 |
| Roughness | PNG | 线性 | Masks |
| 带 Alpha 的图层 | PNG，RGBA | sRGB | BC7，Alpha 保留 |

**可平铺贴图**必须在文件名或 manifest 中标记，运行时门禁会检查其接缝指标。

### 5.5 矢量（GeoJSON）

| 项 | 契约 |
| --- | --- |
| 格式 | FeatureCollection，EPSG 需在 `meta.crs` 中声明 |
| 图层 | `roads` / `water` / `boundaries` |
| 属性 | 道路：`class` / `width_m` / `bridge`；水系：`width_m` / `level` |
| 精度 | 坐标保留 6 位小数以内 |
| 拓扑 | 必须已通过 `repair_topology`，自交数为 0 |

### 5.6 符号索引

契约见《道具化地图与 3D 世界同源生成设计》§7，字段固定为：`region_id` / `projection` / `center` / `map_extent_m` / `paper` / `texture_size` / `symbols[]` / `decorations[]`。

`symbols[]` 每项：`id` / `type` / `name` / `name_en` / `uv` / `world` / `importance`。

---

## 6. UE 侧接口

### 6.1 ue_bridge.runtime — 运行时生成（E）

~~~
class RuntimeConfig:
    theme_dir: str
    morpheme_dir: str
    asset_root: str
    max_generate_ms: int = 1000
    retry_limit: int = 3
    run_gates: bool = True
    gate_subset: list[str] = ["connectivity", "coverage"]

class FloorInstance:
    tower_id: str
    floor_index: int
    branch_id: str
    walkable: Shape
    wall_band: Shape
    monsters: list[MonsterPoint]
    vegetation: list[VegPoint]
    entrance: PlanPoint
    exit: PlanPoint
    issues: list[Issue]

class MapGenRuntime:
    def initialize(self, config: RuntimeConfig) -> None
    def get_theme(self, theme_id: str) -> ThemeSpec
    def create_tower(self, tower_id: str, theme_id: str, tower_seed: int,
                     floor_specs: list[FloorSpec]) -> "TowerInstance"
    def generate_floor(self, tower_id: str, floor_index: int,
                       branch_id: str = "main") -> FloorInstance
    def dispose(self) -> None
~~~

| 约定 | 说明 |
| --- | --- |
| generate_floor 必须确定性 | 同 (tower_id, floor_index, branch_id) 必得完全相同的实例 |
| 耗时受 max_generate_ms 约束 | 超时抛 `RuntimeBudgetError` |
| 门禁失败时的行为 | 在 retry_limit 内重生成；仍失败则抛出 `ValidationError` 并附带 issues |

### 6.2 ue_bridge.scene — 场景装配（E）

~~~
class SceneAssembler:
    def build_floor(self, instance: FloorInstance, actor_root: object) -> list[object]
    def build_floor_mesh(self, walkable: Shape, *, resolution: float = 0.25) -> object
    def build_wall_mesh(self, wall_band: Shape, *, height_m: float, thickness_m: float) -> object
    def spawn_vegetation(self, points: list[VegPoint], *, no_collision: bool = True) -> object
    def spawn_monsters(self, points: list[MonsterPoint]) -> object
    def place_markers(self, entrance: PlanPoint, exit: PlanPoint) -> list[object]
~~~

| 约定 | 说明 |
| --- | --- |
| 植被必须 no_collision | 保证「玩家可通过」不被破坏 |
| 墙体网格来源可切换 | 默认用离线三角化结果；可选切换到 Geometry Script 挤出（见决策 B3） |

### 6.3 ue_bridge.editor — 编辑器侧（E）

~~~
class EditorTools:
    def import_floor_from_manifest(self, manifest_path: str) -> object
    def batch_generate(self, tower_specs: list[dict], out_dir: str) -> list[str]
    def regenerate_floor(self, region_asset, floor_index: int, branch_id: str) -> None
~~~

Commandlet 入口（用于 CI 与无人值守）：

~~~
UnrealEditor-Cmd.exe <Project> -run=MapGenDiffusion ^
  -theme=frostbite -tower=T_FROST_01 -out=D:/UE5/Generated/T_FROST_01 ^
  -seed=91827364 -floors=10 -gates=on
~~~

| 参数 | 说明 |
| --- | --- |
| `-theme` | 主题 spec 路径或 id |
| `-tower` | 塔 id |
| `-out` | 输出根目录 |
| `-seed` | 塔级种子 |
| `-floors` | 生成层数；支线由主题/塔配置的 branch_plan 决定 |
| `-gates` | on/off，是否跑门禁 |

### 6.4 自定义资产类型

~~~
UMapGenRegion : UObject
  RegionId       : FString
  ManifestPath   : FString          # 相对 Content 的路径
  ManifestSha256 : FString
  ThemeId        : FString
  ThemeVersion   : int32
  Floors         : TArray<FMapGenFloorRef>
  Assets         : TMap<FString, TSoftObjectPtr<UObject>>

struct FMapGenFloorRef:
  FloorIndex : int32
  BranchId   : FString
  Seed       : int64
  Actor      : TSoftObjectPtr<AActor>
~~~

| 约定 | 说明 |
| --- | --- |
| ManifestPath 指向的文件是唯一真相源 | 资产只是引用，删了可从 manifest 重建 |
| ManifestSha256 与文件不一致时告警 | 提示资源可能被手工改动 |

### 6.5 母材质契约

代码通过**命名输入引脚**写入参数，因此母材质的输入名是接口的一部分。

`M_Parchment_Master` 必需输入：

| 引脚 | 类型 | 说明 |
| --- | --- | --- |
| `ParchmentBase` | Texture2D | 羊皮纸底（可平铺） |
| `ParchmentNormal` | Texture2D | 纤维法线 |
| `ParchmentRough` | Texture2D | 粗糙度 |
| `MacroVariation` | Texture2D | 宏观打散噪声 |
| `Layer0..Layer3` | Texture2D | 地形图层（符号 / 设色 / 水 / 墨线） |
| `Layer0Weight..Layer3Weight` | Scalar | 来自 Landscape Layer Blend 的权重 |
| `InkOverlay` | Texture2D | 墨线层（带 Alpha） |
| `EdgeFoxing` | Texture2D | 边缘褐化 |

必需标量参数：

| 参数 | 默认 | 说明 |
| --- | --- | --- |
| `ParchmentTilingScale` | 0.03 | 世界单位到 UV 的缩放 |
| `MacroVariationStrength` | 0.08 | 宏观打散强度 |
| `InkOpacity` | 1.0 | 墨线不透明度 |
| `FoxingStrength` | 0.6 | 边缘褐化强度 |
| `NormalStrength` | 0.15 | 法线强度 |

材质实例命名：`MI_<ThemeId>_<Surface>`，例如 `MI_Frostbite_Floor` / `MI_Frostbite_Wall`。**母材质全局唯一**，所有主题实例由它派生。

### 6.6 Landscape 导入契约

| 项 | 契约 |
| --- | --- |
| 高度图分辨率 | 2017 / 4033 / 8129 |
| 高度图格式 | 16-bit 灰度 PNG，线性 |
| Z Scale | 与 manifest 的 `meta.z_scale` 一致 |
| 权重图 | 与高度图同分辨率，8-bit 灰度 |
| 图层顺序 | 权重图图层名顺序 = 母材质 `Layer0..Layer3` 顺序 |
| 组件数 | 由分辨率与目标组件尺寸推导，需在 manifest 中记录 |

---

## 7. UE 内置 Python 的运行约束

这是运行时生成（D-01）的工程前提，需在实现中固化。

| 项 | 约束 | 状态 |
| --- | --- | --- |
| Python 版本 | UE 捆绑版本随引擎版本变化：5.0~5.2 → 3.9，5.3~5.6 → 3.11，5.7+ → 3.12 | 版本矩阵已确定；项目实际版本待探测脚本确认 |
| numpy / scipy / shapely 可用性 | 三包在 UE 的全部 Python 版本上均有 win_amd64 wheel；官方插件固定提供 numpy 1.26.4 与 scipy 1.11.4，**不含 shapely** | **已核实**（清单 §1.3） |
| 依赖供给 | 一律以项目内 vendored 目录分发，经 Project Settings > Plugins > Python 的 Additional Paths 挂载 | 已定（清单 §1.3.4） |
| Shipping 打包 | UE 默认不把 Python 打进 Shipping 构建，必须显式启用；且 Additional Paths 在打包构建中是否生效待验证 | **必须在打包版中实测**（U2 / U3b） |
| 生成耗时预算 | 进入塔时的生成必须低于 `max_generate_ms`（默认 1000ms） | 必须保证 |
| 线程模型 | UE 内置 Python 的 GIL 与主线程约束 | 必须确认 |
| 确定性 | 不得依赖时间、进程 id、字典遍历序 | 强制（D-05） |
| 探测手段 | `tools/verify_ue_python_env.py` 输出人读摘要 + JSON 报告 | 已提供并自测通过 |

### 7.1 若核心依赖不可用

按《落码前置确认清单》§1.3.4 与 §7.4 处理（路径 a 已选定，vendored 目录形态）：

| 路径 | 触发条件 | 动作 |
| --- | --- | --- |
| a | **默认路径，已选定** | 依赖以项目内 vendored 目录随项目分发，经 Additional Paths 挂载；core 接口不变 |
| b | 无法 vendored 且不愿重议 B2 | 洞腔场、距离场、形态学、布尔运算下沉到 C++，core 改为调用层（**违反 B2，需重议**） |
| c | U2 / U3b 判定打包构建中 vendored 不可达，或运行时预算不可接受 | 运行时改为读取离线缓存，弱化 B4 |

**依赖可获得性已核实**（清单 §1.3）：numpy / scipy / shapely 在 UE 的全部 Python 版本上均有可用 wheel，差别只在供给方式。剩余待确认项只有 U1~U4，需在 UE 机器上跑一次 `tools/verify_ue_python_env.py` 落档。

---

## 8. 接口稳定性总表

| 接口 | 级别 | 备注 |
| --- | --- | --- |
| `Rng` | S | 确定性是跨模块契约 |
| `GeometryOps` | S | 算子语义与容差约定 |
| `Manifest` 结构 | S | schema 版本化管理 |
| `ThemeSpec` / `EffectiveParams` | S | 主题是跨模块语言 |
| `MorphemeLibrary` | S | 语素 id 是数据契约 |
| `PlanefieldGenerator` | S | 输出结构与 issues 约定 |
| `MonsterPlacer` / `VegetationPlacer` | S | 报告字段是门禁输入 |
| `Gate` / `Issue` | S | 门禁结果格式 |
| `AssetExporter` | S | 导出格式契约 |
| `GeodesicField` | E | 实现可能替换为 Fast Marching |
| `VectorLayer` | E | GeoJSON 属性可能扩展 |
| `FloorInstance` | E | 运行时结构 |
| `SceneAssembler` / `EditorTools` | E | UE API 变动风险 |
| `UMapGenRegion` | E | 资产结构可能演进 |

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：分层与三条硬约束、公共约定、core 包 11 个模块的接口、manifest schema v1、导出资产契约、UE 侧接口、母材质契约、稳定性分级 | — |
