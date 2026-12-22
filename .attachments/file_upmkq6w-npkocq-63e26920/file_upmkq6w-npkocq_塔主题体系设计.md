
---

# 塔主题体系设计：主题一致性跨层传递

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.1 |
| 日期 | 2026-12-21 |
| 状态 | 已评审 |
| 需求 | 每个塔有各自主题；同一塔的不同塔层必须符合同一主题 |
| 上游文档 | 《塔结构双地图体系设计》v1.1、《UE5 扩散地图生成模块设计方案》v1.3、《hand_ink_parchment 风格规范 与 P0 实施方案》v1.1 |

---

## 0. 核心思路

一句话：**把主题表示成结构化参数向量，而不是提示词；让随机性由种子控制、主题由参数控制，两者正交。**

这与上游「骨架与风格正交」「几何与材质正交」是同一个设计模式，只是这次正交的两端是**主题**与**随机性**。

提示词方案失败的原因：提示词是自然语言，对它的解释在每一次采样、每一个上下文里都不完全一致，且无法判定"是否符合"。参数方案则可以：

| 能力 | 提示词方案 | 参数方案 |
| --- | --- | --- |
| 跨层一致性 | 靠概率，无法保证 | 显式传入同一份参数，可验证 |
| 强度可调 | 靠改词 | 靠改数值 |
| 自动门禁 | 基本不可能 | 可逐项判定 |
| 存储与复现 | 存字符串 | 存结构化 spec，可哈希 |
| 主题混合 / 插值 | 靠改词试 | 靠参数插值 |
| 主题变体 | 靠重写 prompt | 同一 spec + 不同种子 |

---

## 1. 三条必须分开的轴

需求里"同一塔的各层符合同一主题"这句话里，实际上藏了三条独立的轴，混在一起就会失控：

| 轴 | 定义 | 由什么控制 | 跨层是否相同 |
| --- | --- | --- | --- |
| **A 主题身份** | 这是什么塔：霜噬 / 锈蚀 / 血肉 | ThemeSpec 的固定参数 | **必须相同** |
| **B 深度漂移** | 塔越深越破败、越暗、越密 | ThemeSpec 的深度曲线 | 必须不同，且单调 |
| **C 随机性** | 每层独有的具体形态 | 层级种子 | 必须不同 |

如果把 A 和 B 混在一起（比如靠一句 prompt 描述"深层的塔更破败"），就会出现"某些层像霜塔某些层像别的塔"的漂移。分开之后，A 是常量，B 是单调函数，C 是噪声——三者叠加后，主题一致性与层间差异可以同时成立。

---

## 2. 主题的表示：ThemeSpec

### 2.1 结构

~~~jsonc
{
  "id": "frostbite",
  "display_name": "霜噬之塔",
  "version": 3,
  "theme_seed": 88174203,

  "morphology": {
    "edge_freedom": 0.28,          // 边缘自由度 0~0.4，见 §4
    "erosion_bias": 0.30,          // 洞腔侵蚀上限
    "noise_base_freq": 0.8,
    "domain_warp": 0.26,
    "corridor_width": 3.2,
    "loop_bias": 0.7,              // 环路倾向 0~1
    "morpheme_weights": { "圆形厅堂": 1.0, "蛇形长厅": 0.9, "环形回室": 0.6,
                          "十字厅": 0.4, "八角厅": 0.3, "断裂厅": 0.5,
                          "直廊": 0.8, "折廊": 0.6, "竖井": 0.2, "密室": 0.4 }
  },

  "construction": {
    "wall_style": "rough_natural",   // 砌筑 / 天然岩 / 冰壁 / 骨墙 / 金属板
    "curve_ratio": 0.6,              // 曲线段占比（人工砌筑低、天然高）
    "material_assets": { "floor": "MI_Frostbite_Floor", "wall": "MI_Frostbite_Wall" }
  },

  "palette": {
    "primary": "#93A7B4",
    "secondary": "#5E7C8C",
    "accent": "#C9DDE6",
    "ink_tone": "cold_sepia",
    "light_temperature": 7200,
    "light_intensity": 0.35,
    "fog_density": 0.25
  },

  "ecology": {
    "vegetation_weights": { "冰晶簇": 0.55, "地衣苔藓": 0.25, "霜华草": 0.15, "枯藤": 0.05 },
    "coverage_base": 0.40,
    "coverage_drift": -0.10
  },

  "content": {
    "monster_pool": ["frost_shambler", "ice_wraith", "rime_stalker"],
    "poi_bias": "shrine"
  },

  "diffusion": {
    "lora_id": "hand_ink_parchment",
    "prompt_suffix": "cold blue-grey ice encrusted stone, rime patterns, pale luminous crystal growths",
    "negative_extra": ["warm orange glow", "rust", "vegetation lush"]
  },

  "depth_curve": { /* 见 §5 */ }
}
~~~

### 2.2 强特征与弱特征

每个主题必须声明**1~2 个强特征**（一眼可辨）与若干弱特征（辅助氛围）。这条规则来自两个已知事实：

1. **玩家在地图上看到的是大面积低频区域**，小面积装饰不构成识别特征
2. **强特征必须绑定到可自动判定的指标**，否则门禁无从下手

| 强度 | 载体 | 绑定指标 | 例（霜噬之塔） |
| --- | --- | --- | --- |
| 强特征 1 | 地面主色 | 主色 ΔE | 冷蓝灰，L* 78~86 |
| 强特征 2 | 墙面主材质 | 材质 ID 集合 | 冰壁 / 覆霜岩 |
| 弱特征 | 光照色温与雾 | 色温 ±800K | 7200K |
| 弱特征 | 植被类型 | 分布 KL 散度 | 冰晶簇为主 |
| 弱特征 | 边缘规整度 | 曲折度统计 | 偏高（天然） |
| 弱特征 | 叙事母题 | 人工评审 | 冰棱、冻结的铭文 |

**强特征落在低频大面积元素上，弱特征落在高频细节上**——这与材质分析中「羊皮纸低频主导」的结论同源。

### 2.3 主题库与版本

主题是**模板**，塔是**实例**：

~~~
主题模板 frostbite  ──┬── 塔实例 A（塔种子 1001）→ 10 层，各层形态不同但主题一致
                      └── 塔实例 B（塔种子 1002）→ 10 层，与 A 同主题但整体不同
~~~

主题 spec 独立版本化、可被多个项目复用、可被 fork（基于某主题派生新主题，只改少数字段）。


### 2.4 ThemeSpec 参数字典（完整）

字段分组与命名约定：全小写下划线；数组用「[最小, 最大]」表示；比率类字段取值 0~1；除非注明，所有字段都可被塔实例覆盖（§2.7）。

#### 2.4.1 元数据

| 字段 | 类型 | 范围 | 默认 | 必填 | 消费方 | 说明 |
| --- | --- | --- | --- | --- | --- | --- |
| id | string | 小写下划线 | — | 是 | 全部 | 主题唯一标识，参与种子派生 |
| display_name | string | — | — | 是 | UI | 显示名 |
| version | int | ≥1 | 1 | 是 | 存储 | spec 版本，递增；旧版本保留用于复现 |
| parent_id | string | — | — | 否 | 主题库 | 派生来源主题 id |
| author | string | — | — | 否 | 管理 | — |
| created_at | string | ISO8601 | — | 否 | 管理 | — |
| sha256 | string | hex64 | 自动 | 自动 | 存储 | spec 规范化序列化后的哈希 |

#### 2.4.2 形态 morphology（消费方：PlaneFieldGen）

| 字段 | 类型 | 范围 | 默认 | 必填 | 说明 |
| --- | --- | --- | --- | --- | --- |
| edge_freedom | float | 0~0.40 | 0.15 | 是 | 洞腔可外扩容差系数 × 语素半宽。**主题性格的主旋钮**，见 §4 |
| erosion_bias | float | 0~0.35 | 0.22 | 是 | 洞腔侵蚀深度上限（相对语素半宽） |
| noise_base_freq | float | 0.5~2.0 | 1.0 | 是 | 洞腔噪声基频（相对语素尺寸） |
| noise_octaves | int | 1~6 | 3 | 是 | 噪声倍频数 |
| domain_warp | float | 0~0.40 | 0.15 | 是 | 域扭曲强度 |
| curve_ratio | float | 0~1 | 随 edge_freedom 推导 | 否 | 边界曲线段占比；不填则由 edge_freedom 线性映射 |
| corridor_width_min | float | 米 | 3.0 | 是 | 走廊最窄处，受「玩家可通过」约束 |
| corridor_width_max | float | 米 | 4.5 | 是 | 走廊最宽处 |
| door_width_min | float | 米 | 1.8 | 是 | 门洞净宽 |
| room_min_radius | float | 米 | 2.5 | 是 | 房间内接圆半径下限 |
| loop_bias | float | 0~1 | 0.50 | 是 | 环路倾向，实际追加环路数 = round(loop_bias × 3) |
| branch_bias | float | 0~1 | 0.40 | 是 | 分支倾向 |
| morpheme_weights | map[string,float] | — | — | 是 | 语素权重，使用前归一化 |
| morpheme_ban | string[] | — | 空 | 否 | 禁用语素 id 列表 |
| cavity_protect_ratio | float | 0.25~0.60 | 0.40 | 是 | 保护区半径 × 语素最小半宽 |
| concavity_round | float | 0~1 | 0.50 | 是 | 凹角圆化强度，直接影响怪物可布设性 |
| complexity_cap | float | 0~1 | 0.60 | 是 | 单层形状复杂度上限，超出即修补 |
| symmetry_bias | float | 0~1 | 0.20 | 否 | 布局对称倾向 |

#### 2.4.3 构造 construction（消费方：材质选择器 / 墙体生成）

| 字段 | 类型 | 取值 | 默认 | 必填 | 说明 |
| --- | --- | --- | --- | --- | --- |
| wall_style | enum | masonry / rough_natural / ice / bone / metal / organic / fluid / ruin | — | 是 | 墙体材质大类 |
| floor_style | enum | dirt / flagstone / ice / metal_grate / bone / flesh / sand / moss_carpet / rime_stone | — | 是 | 地面材质大类 |
| wall_height | float | 米 | 4.0 | 是 | 墙高 |
| wall_thickness | float | 米 | 0.6 | 是 | 墙带厚度（用于轮廓外扩生成墙体） |
| pillar_ratio | float | 0~1 | 0.05 | 否 | 壁柱 / 支撑柱出现比例 |
| arch_ratio | float | 0~1 | 0.20 | 否 | 拱券出现比例 |
| rubble_ratio | float | 0~1 | 0.10 | 否 | 碎石瓦砾比例 |
| stalactite_ratio | float | 0~1 | 0.00 | 否 | 石钟乳 / 冰锥比例（天然洞主题高，人工低） |
| material_assets | map[string,string] | — | — | 是 | 材质实例族命名，如 floor → MI_Frostbite_Floor |

#### 2.4.4 调色板 palette（消费方：材质 / 光照 / 平面图渲染）

| 字段 | 类型 | 范围 | 默认 | 必填 | 说明 |
| --- | --- | --- | --- | --- | --- |
| primary | hex | — | — | 是 | 地面主色，**强特征首选载体** |
| secondary | hex | — | — | 是 | 次色（阴影 / 坡面） |
| accent | hex | — | — | 是 | 强调色（边界线、符号、装饰） |
| paper_tone | hex | — | — | 否 | 地图设色基色 |
| ink_tone | enum | warm_sepia / cold_sepia / grey / black | — | 是 | 墨色基调 |
| ink_saturation | float | 0~1 | 0.22 | 否 | 墨色饱和度 |
| light_temperature | int | 2000~9000 K | 4000 | 是 | 主光源色温 |
| light_intensity | float | 0~1 | 0.40 | 是 | 主光源强度 |
| ambient_tint | hex | — | — | 否 | 环境光染色 |
| fog_density | float | 0~1 | 0.20 | 是 | 雾浓度 |
| fog_color | hex | — | — | 否 | 雾色，默认取 secondary |
| emissive_ratio | float | 0~1 | 0.05 | 否 | 自发光元素占比（晶体、菌类） |

#### 2.4.5 生态 ecology（消费方：植被布点）

| 字段 | 类型 | 范围 | 默认 | 必填 | 说明 |
| --- | --- | --- | --- | --- | --- |
| vegetation_weights | map[string,float] | — | — | 是 | 植被类型权重，归一化后使用 |
| vegetation_ban | string[] | — | 空 | 否 | 禁用植被类型 |
| coverage_base | float | 0~1 | 0.35 | 是 | 基准覆盖度 |
| coverage_drift | float | -0.3~0.3 | 0.00 | 是 | 随深度的覆盖度增量 |
| coverage_noise_scale | float | 0~1 | 0.40 | 是 | 覆盖度低频噪声尺度 |
| vegetation_variants | map[string,int] | ≥2 | 2 | 否 | 每类植被的变体数下限 |
| vegetation_max_height | float | 米 | 0.8 | 是 | 植被最大高度（不影响通行） |
| vegetation_collision | enum | none / soft | none | 是 | **必须 none**，否则违反「玩家可通过」 |

#### 2.4.6 内容 content（消费方：怪物 / POI）

| 字段 | 类型 | 范围 | 默认 | 必填 | 说明 |
| --- | --- | --- | --- | --- | --- |
| monster_pool | string[] | — | — | 是 | 浅层怪物池 |
| monster_pool_deep | string[] | — | 空 | 否 | 随深度追加的怪物 |
| density_base | float | 只 / 100 m² | 0.50 | 是 | 基准密度 |
| density_drift | float | 只 / 100 m² | 0.20 | 是 | 随深度的密度增量 |
| coverage_radius | float | 米 | 6.0 | 是 | 覆盖半径 r_cov，**决定「每处都有怪」的严格程度** |
| monster_blocking | enum | none / soft | none | 是 | 怪物是否阻挡玩家（§6 塔层文档的模式 A/B） |
| poi_bias | enum | shrine / workshop / crypt / machinery / treasure / none | shrine | 是 | 地物倾向 |
| poi_count | int | [0, 12] | [2, 6] | 是 | POI 数量区间 |
| boss_floor | bool | — | false | 是 | 是否为首领层 |

#### 2.4.7 扩散 diffusion（消费方：平面图渲染 / 材质生成）

| 字段 | 类型 | 范围 | 默认 | 必填 | 说明 |
| --- | --- | --- | --- | --- | --- |
| lora_id | string | — | hand_ink_parchment | 是 | 风格 LoRA 标识 |
| lora_scale | float | 0~1.5 | 0.85 | 是 | 风格强度 |
| prompt_suffix | string | — | — | 是 | 主题特征描述，追加在基础提示词后 |
| negative_extra | string[] | — | 空 | 否 | 主题专属负向词 |
| controlnet_scales | map | depth / line / normal | — | 否 | 结构约束权重覆盖 |
| wrap_mode | enum | half_offset / full_grid | half_offset | 是 | 平铺方式，天然纤维主题用半偏移 |
| steps | int | 20~50 | 30 | 是 | 采样步数 |
| guidance | float | 4~9 | 6.5 | 是 | 提示词强度 |
| scheduler | string | — | dpmpp_2m_karras | 是 | 采样器 |

#### 2.4.8 深度曲线 depth_curve

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| keys | array | 关键帧数组，每帧含 depth 与一组参数 |
| easing | enum | linear / smoothstep / ease_in / ease_out，默认 smoothstep |
| curve_rules | map[string,enum] | 每个字段的跨深度组合规则，见 §2.5 |
| style_switches | array | 材质与构造的深度切换表，每项含 field / at_depth / from / to |
| pool_schedule | array | 怪物池的深度追加表，每项含 at_depth / add |

关键帧字段的 depth 取值必须从 0 递增到 1；首末帧的 depth 必须是 0 和 1。

#### 2.4.9 身份不变量 identity_invariants

可自动判定、任何层都不得违反的条件。

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| primary_hue_range | [float,float] | 地面主色相区间（度） |
| primary_lightness_range | [float,float] | 地面主色明度区间 |
| material_class_allowed | string[] | 地面与墙面材质大类的白名单 |
| dominant_vegetation_min | float | 优势植被占比下限 |
| light_temp_range | [int,int] | 光源色温区间 |
| edge_freedom_range | [float,float] | 边缘自由度区间 |
| monster_pool_required | string[] | 怪物池必须包含的基础怪物 |

### 2.5 深度曲线的组合规则

curve_rules 指定每个字段在跨深度时的混合方式。**不同类型不能一律线性**——这是主题漂移出错的主要来源。

| 规则 | 含义 | 适用字段 |
| --- | --- | --- |
| lerp | 线性插值 | 连续量 |
| lerp_lab | 在 Lab 感知空间插值 | **颜色插值必须用这一条**，RGB 直接插值会让中间色发灰偏色 |
| smoothstep | 平滑插值 | 连续量（默认） |
| max | 取最大值 | 侵蚀深度、复杂度上限 |
| monotone_decay | 单调衰减 | 光强、雾密度 |
| monotone_growth | 单调增长 | 覆盖度、怪物密度 |
| threshold_switch | 到阈值整体切换 | 材质大类、wall_style |
| append | 随深度追加条目 | 怪物池、POI 类型 |
| fixed | 不随深度变化 | edge_freedom、覆盖半径、净宽约束 |

**固定类字段（fixed）是主题身份的地基**：边缘自由度、覆盖半径、净宽下限这些一旦随深度漂移，跨层一致性门禁就会持续报警。

### 2.6 身份不变量的判定方式

| 不变量 | 判定方法 | 失败处置 |
| --- | --- | --- |
| primary_hue_range | 从该层地面区域采样主色，转 HSV 取色相 | 阻断，回退该层的调色板来源 |
| primary_lightness_range | 同上，取 L | 阻断 |
| material_class_allowed | 解析材质清单 | 阻断，替换材质 |
| dominant_vegetation_min | 统计植被类型占比 | 阻断，重排植被权重 |
| light_temp_range | 采样渲染结果的色温 | 阻断，重设光照 |
| edge_freedom_range | 由边界曲折度反推 | 阻断，重设洞腔参数 |
| monster_pool_required | 检查怪物池 | 阻断，补齐池 |

### 2.7 塔实例覆盖与分支计划

主题是模板，塔是实例。塔在主题基础上做**局部覆盖**，但覆盖必须受不变量约束。

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| tower_id | string | 塔唯一标识 |
| tower_seed | int | 塔级种子 |
| floor_count | int | 主线层数 |
| overrides | map | 字段路径 → 覆盖值，路径形如 morphology.loop_bias |
| branch_plan | array | 分支层定义 |

| 覆盖类型 | 允许 | 禁止 |
| --- | --- | --- |
| 连续量（loop_bias、density_base 等） | 允许，但必须在主题给定区间内 | 越界 |
| 材质大类 | 允许 | 超出 material_class_allowed 白名单 |
| 怪物池 | 允许追加 | 移除 monster_pool_required |
| edge_freedom | 不允许 | 会破坏主题性格的主旋钮 |

branch_plan 每项：

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| branch_id | string | 分支标识，参与种子派生 |
| parent_floor | int | 挂在哪一层 |
| kind | enum | treasure / shop / shrine / machinery / boss |
| depth_ratio | float | 继承父层，允许 ±0.05 微调 |
| area_scale | float | 面积相对父层的比例 |


---

## 3. 主题如何渗透到各生成器

每个生成器都有一个**主题适配器**，把 ThemeSpec 的相关字段翻译成本模块的参数。适配器是主题渗透的唯一通道——新增生成器时，只需实现一个适配器，不必改主题 spec。

| 生成器 | 读取的主题字段 | 产生的具体影响 |
| --- | --- | --- |
| PlaneFieldGen | morphology.edge_freedom / erosion_bias / noise_base_freq / domain_warp / corridor_width / loop_bias / morpheme_weights | 层形状的整体性格 |
| 材质选择器 | construction.wall_style / material_assets、palette.* | 地面与墙的材质 ID、颜色、粗糙度、苔藓覆盖强度 |
| 光照生成器 | palette.light_temperature / light_intensity / fog_density | 光源色温与强度、雾 |
| 植被布点 | ecology.vegetation_weights / coverage_base | 植被类型分布与总量 |
| 怪物生成器 | content.monster_pool | 怪物类型池 |
| POI 生成器 | content.poi_bias | 地物倾向（神殿 / 工坊 / 墓室） |
| 平面图渲染 | diffusion.* | 羊皮纸地图设色与装饰母题 |
| 大地图影响场 | 全部 | 塔周边大地图的氛围染色，见 §3.2 |

### 3.1 适配器的统一接口

每个适配器遵循同一形状，便于新增与测试：

~~~
adapt(module_state, theme_spec, effective_params) → module_state'
~~~

其中 `effective_params` 是**该层实际生效的主题参数**（已含深度漂移与随机抖动），见 §5。

### 3.2 塔对大地图的影响场

塔的主题还应轻微影响大地图中塔周边的大地图氛围，让两个系统在视觉上产生联系：

| 影响项 | 作用范围 | 强度 |
| --- | --- | --- |
| 地面设色偏冷 / 偏锈等 | 塔周围半径 1.5~3 km | 弱（不影响大地图的主题身份） |
| 局部雾或天气 | 同上 | 弱 |
| 植被类型偏置 | 同上 | 弱 |

实现上是**大地图生成时的一次加权混合**，不是独立系统。影响场是软性的，不得改变大地图本身的生成规则。

---

## 4. 关键机制：边缘自由度

这是把「语素骨架 + 洞腔填充」从固定混合变成**连续可调混合**的单一旋钮。

上游 §3.9 的洞腔填充有两条约束：「只向内侵蚀」与「保护区清零」。现在引入主题参数 `edge_freedom`：

~~~
洞腔可外扩容差 = theme.morphology.edge_freedom × 语素半宽
~~~

| edge_freedom | 效果 | 对应主题 | 语言 |
| --- | --- | --- | --- |
| 0.03~0.08 | 洞腔严格贴合原型，边界近乎直边多边形 | 人工砌筑、机械造物 | 「几何、规整、可重复」 |
| 0.12~0.20 | 边界轻微起伏，仍读得出原型 | 粗石砌筑、旧木构 | 「有人工痕迹但不精细」 |
| 0.24~0.32 | 洞腔明显外扩，原型只提供大致位置与规模 | 天然洞窟、侵蚀岩体 | 「有机、无秩序」 |
| 0.34~0.40 | 洞腔主导，原型近乎只是占位 | 血肉、异变、腐败塔 | 「完全失控」 |

这条参数同时影响：

1. 洞腔与原型边界的取交容差
2. 边界平滑的强度（自由度高 → 平滑少，保有机）
3. 曲线段占比 `curve_ratio` 的取值范围
4. 保护区半径的相对量（自由度高 → 保护区相对更小，但绝不为 0）

**这解决了「千奇百怪」与「主题一致」的表面矛盾**：每层都千奇百怪，但所有层的「有机程度」都落在主题给定的区间内。玩家看到的不是"每层都随机"，而是"每一层都是同一种有机程度的东西"。

---

## 5. 深度漂移：同一主题下的层次

### 5.1 有效参数合成

~~~
θ_floor = Combine( theme.base , theme.depth_curve(depth_ratio) , jitter(floor_seed) )
~~~

`depth_ratio` = 该层深度在全塔中的归一化位置（0 = 最浅，1 = 最深）。

各字段的组合规则不同，不能一律线性：

| 字段类型 | 组合方式 | 例 |
| --- | --- | --- |
| 连续量（侵蚀深度、覆盖度、光强、雾密度） | 线性插值 + 微抖动 | 覆盖度 0.40 → 0.55 |
| 概率权重（语素权重、植被权重） | 归一化线性混合 + 微抖动 | 冰晶簇占比随深度上升 |
| 离散量（材质 ID、怪物类型池） | 按深度阈值切换 + 从池中采样 | 浅层无冰、深层出现冰壁 |
| 不可混合量（色温） | 在主题给定的色阶上按深度插值 | 7200K → 5400K |

### 5.2 漂移的约束

漂移必须**单向且不破坏身份**：

| 类别 | 允许漂移 | 禁止漂移 |
| --- | --- | --- |
| 形态 | 侵蚀深度、覆盖度、语素权重 | 边缘自由度的区间 |
| 材质 | 材质子集（深冰换浅冰）、颜色明度、苔藓覆盖强度 | 材质 ID 的主类（霜塔不能变成石塔） |
| 生态 | 植被类型比例、总量 | 优势植被类型（冰晶簇不能消失） |
| 光照 | 色温、强度、雾密度 | 光源色相的大方向 |
| 内容 | 怪物池扩充、深层专属怪物 | 池的底层（霜塔不能刷石头怪） |

这需要为每个主题显式写一条 **身份不变量**（如"主色相必须落在冷蓝区间内"、"优势植被占比 ≥ 25%"），门禁据此判定。

### 5.3 三个主题实例

| | 霜噬之塔 | 锈蚀之塔 | 血肉之塔 |
| --- | --- | --- | --- |
| edge_freedom | 0.28（天然冰洞） | 0.08（人造金属构） | 0.38（完全失控） |
| 形态语素 | 蛇形长厅、环形回室偏多 | 十字厅、直廊偏多，环路多 | 断裂厅、密室偏多，窄走廊 |
| 地面 | 冰层 / 覆霜石板 | 锈蚀金属格栅、锈石板 | 血肉地毯、碎骨板 |
| 墙面 | 覆霜岩壁、冰壁 | 铆接金属板、管线 | 骨墙、肉壁 |
| 主色 | 冷蓝灰 #93A7B4 | 锈橙褐 #8A5A34 | 暗血红 #6E2A2C |
| 光照 | 冷白 7200K，弱 | 昏黄 3400K，中 | 暗红 2200K，极弱 |
| 优势植被 | 冰晶簇 | 锈菌、地衣 | 腐肉藤、骨骸植物 |
| 浅层 | 干净、规整、光线足 | 干燥、少锈、结构清晰 | 尚有秩序，装饰性纹样 |
| 深层 | 覆满冰刺、浓雾 | 重锈、渗水、结构变形 | 完全血肉化，形态崩解 |
| 身份不变量 | 主色相冷、优势植被为冰晶 | 主色相暖锈、优势植被为锈菌 | 主色相红、墙材质必为生物质 |

三个主题在浅层就已明显不同，深层差异进一步放大——**浅层负责可识别，深层负责递进感**。

---

## 6. 种子派生与随机性

~~~
tower_seed = hash(theme_id, theme_version, tower_index)
floor_seed = hash(tower_seed, floor_index, branch_id)
~~~

| 用途 | 种子来源 |
| --- | --- |
| 塔级（塔位选择、塔的尺寸与外观） | tower_seed |
| 层形状、洞腔噪声、植被布点、怪物类型 | floor_seed |
| 层内具体随机（怪物位置、装饰抖动） | hash(floor_seed, sub_index) |

**规则**：随机只能影响主题允许的分布（离散分布的抽样），绝不能影响主题参数本身。抖动幅度由 `jitter_scale` 控制，且每字段可单独关闭。

层的生成是**并行**的（每层独立种子，只依赖上一层的出口参数），所以 10~20 层可以同时算。

---

## 7. 主题一致性门禁

### 7.1 单层检查（该层是否像这个主题）

| 检查 | 方法 | 判据 |
| --- | --- | --- |
| 主色一致 | 采样地面区域主色，与 palette.primary 比较 | ΔE ≤ 6 |
| 材质 ID 合法 | 解析该层材质清单 | 必须属于主题允许集 |
| 强特征存在 | 强特征检测器 | 1~2 个强特征全部命中 |
| 边缘规整度 | 从边界曲折度统计估计 | 落在主题给定区间 |
| 侵蚀程度 | 从边界噪声频谱估计 | 与深度预期匹配 |
| 植被分布 | 类型分布与 ecology 权重的 KL 散度 | ≤ 0.25 |
| 光照色温 | 从渲染采样 | 与预期 ±800K |
| 身份不变量 | 逐条检查 §5.2 的不变量 | 全部满足 |

### 7.2 跨层检查（同一塔的层之间是否一致）

这是直接对应需求「同一个塔的不同塔层符合同一主题」的检查：

| 检查 | 方法 | 判据 |
| --- | --- | --- |
| 材质族一致 | 各层材质大类是否都落在主题白名单内，且家族交集非空 | 覆盖 ≥ 80% 的层 |
| 逐层色准 | 每层主色与**该层深度处的主题期望色**比较 | ΔE ≤ 6 |
| 漂移幅度 | 实测跨层主色漂移 vs 主题声明的漂移曲线 | ≤ 声明漂移 × 1.3，且方向与深度正相关 |
| 边缘规整度一致 | 各层曲折度的离散度（edge_freedom 为 fixed 字段，理论离散度应接近 0） | 标准差 ≤ 主题允许值 |
| 语素族一致 | 各层语素权重向量到**主题基准权重**的距离（不是各层互比） | 平均分布距离 ≤ 0.25，且各层语素 ⊆ 主题允许族 |
| 逐层光照色准 | 每层色温与该层深度处的期望色温比较 | ≤ 400K；跨层极差不作独立判据 |
| 漂移方向正确 | 各层参数与深度的相关性 | 必须单调（深度越深，覆盖度/侵蚀越高、光强越低） |

**漂移方向检查**很重要：如果某层"比浅层更破败"，说明该层用了错误的深度参数，主题体系在此处断裂。

### 7.3 人工评审部分

叙事层（层名、铭文、装饰母题）无法自动判定，保留人工评审：

| 项 | 评审方式 |
| --- | --- |
| 主题第一印象 | 盲测：给评审者看单层截图，问"像不像霜噬之塔"，一致率 ≥ 80% |
| 层间观感 | 并排看 4 层，确认"像同一个塔的不同层" |
| 命名 | 层名是否匹配该层的主题与深度 |

---

## 8. 素材侧：主题需要多少个 LoRA

一个关键的成本决策：**不要每个主题训练一个 LoRA。**

| 层级 | 内容 | 覆盖比例 | 成本 |
| --- | --- | --- | --- |
| L1 通用 PBR 材质库 | 岩石 / 砖石 / 泥土 / 冰 / 金属 / 骨 / 沙 / 苔藓，含颜色与参数变体 | 约 80% 的主题 | 一次性 |
| L2 主题专属材质微调 | 少数特殊主题（血肉、机械）的表面特征 | 约 20% 的主题 | 每个主题一次 LoRA |

大多数主题（霜、锈、腐木、苔、砂）用 **L1 + 主题参数化**即可覆盖：材质 ID 选哪几种、颜色偏移多少、粗糙度、苔藓覆盖强度、光泽。真正需要 L2 的只有表面结构本身独特的主题（血肉、镜面金属、黏液）。

平面图渲染同理：羊皮纸 LoRA 是共享的，主题差异通过 `diffusion.prompt_suffix` 与设色偏好表达，不需要每主题一个 LoRA。

---

## 9. Manifest 扩展

~~~jsonc
{
  "theme": {
    "id": "frostbite",
    "version": 3,
    "sha256": "…"
  },
  "tower": {
    "tower_id": "T_FROST_01",
    "tower_seed": 91827364,
    "floor_count": 14
  },
  "floors": [
    {
      "floor_index": 7,
      "branch_id": "main",
      "floor_seed": 4471029,
      "depth_ratio": 0.50,
      "effective_params": { "erosion_bias": 0.30, "coverage": 0.42, "light_intensity": 0.34, "…": "…" },
      "theme_gate": { "passed": true, "notes": [] }
    }
  ]
}
~~~

`effective_params` 必须落盘：它是复现该层的真正依据，比"重新跑一遍主题"精确得多。

---

## 10. UE5 侧

| 资产 | 类型 | 说明 |
| --- | --- | --- |
| `UTowerThemeSpec` | DataAsset | ThemeSpec 的 UE 侧镜像，可被资产引用与美术编辑 |
| `MI_<Theme>_<Surface>` | Material Instance | 主题绑定的材质族，如 MI_Frostbite_Floor / MI_Frostbite_Wall |
| `LP_<Theme>_Light` | Light Profile | 主题的光照配置 |
| `MapGenRegion` | 自定义资产 | 引用 ThemeSpec + floors 段 |

材质实例族按主题命名并集中管理，与母材质的关系保持「一个母材质 + N 个主题实例」的层级，避免主题之间产生风格漂移。

---

## 11. 风险

| # | 风险 | 影响 | 缓解 |
| --- | --- | --- | --- |
| TH1 | 深度漂移累积后主题身份被冲淡 | 深层看起来不像该塔 | 身份不变量逐条门禁；漂移上限写死在深度曲线里 |
| TH2 | 主题字段在某个生成器里被忽略 | 该层"部分跑偏" | 适配器统一接口 + 适配器覆盖度检查（每个生成器必须声明它读哪些字段） |
| TH3 | 主题 spec 改动导致已有塔不可复现 | 存档失效 | spec 版本化 + 落盘 effective_params + sha256 锁定 |
| TH4 | 塔主题与大地图氛围影响场互相污染 | 大地图失去自身主题 | 影响场只做弱混合，且不参与大地图的门禁 |
| TH5 | 主题库扩张后维护成本上升 | 迭代变慢 | 主题参数化优先于新增 LoRA（§8）；主题可 fork 派生 |
| TH6 | 跨层门禁在层数多时开销大 | 生成变慢 | 门禁用采样统计而非全量；逐层生成时增量判定 |

---

## 12. 待决策项

| # | 决策项 | 选项 | 影响 | 阻塞性 |
| --- | --- | --- | --- | --- |
| TH-D1 | 主题的存储形态 | UE DataAsset / 外部 JSON + 导入 / 两者同步 | 美术能否在编辑器内改主题 | 中 |
| TH-D2 | 深度漂移的强度 | 保守（各层差异小）/ 激进（深层剧变） | 塔的节奏感 | 中 |
| TH-D3 | 主题是否影响大地图 | 有影响场 / 完全独立 | 两个系统是否视觉关联 | 低 |
| TH-D4 | 主题是否需要运行时可切换 | 固定 / 运行时切换（如法器改变塔性质） | 是否需要动态重建材质 | 高（影响面极大） |
| TH-D5 | 跨层门禁的严格度 | 全部阻断 / 仅提示 | 迭代速度与质量的取舍 | 中 |


---

## 13. 完整配置示例：霜噬之塔

本节给出一个从主题到 11 层配置（10 层主线 + 1 层支线）的完整实例。所有数值为真实计算结果，可直接作为回归基线。

### 13.1 完整 ThemeSpec（frostbite v3）

~~~jsonc
{
  "id": "frostbite",
  "display_name": "霜噬之塔",
  "version": 3,
  "parent_id": null,
  "author": "level-team",
  "created_at": "2026-12-21",
  "sha256": "auto",

  "morphology": {
    "edge_freedom": 0.28,
    "erosion_bias": 0.30,
    "noise_base_freq": 0.8,
    "noise_octaves": 4,
    "domain_warp": 0.26,
    "curve_ratio": 0.62,
    "corridor_width_min": 3.0,
    "corridor_width_max": 4.4,
    "door_width_min": 1.8,
    "room_min_radius": 2.5,
    "loop_bias": 0.70,
    "branch_bias": 0.35,
    "cavity_protect_ratio": 0.38,
    "concavity_round": 0.55,
    "complexity_cap": 0.65,
    "symmetry_bias": 0.15,
    "morpheme_weights": {
      "圆厅": 1.00, "椭圆穹室": 0.90, "断裂厅": 0.60, "十字厅": 0.45,
      "八角厅": 0.40, "蛇形长厅": 0.85, "环形回室": 0.70,
      "直廊": 0.85, "折廊": 0.65, "竖井": 0.20, "密室": 0.35
    },
    "morpheme_ban": []
  },

  "construction": {
    "wall_style": "rough_natural",
    "floor_style": "flagstone",
    "wall_height": 4.5,
    "wall_thickness": 0.7,
    "pillar_ratio": 0.05,
    "arch_ratio": 0.10,
    "rubble_ratio": 0.15,
    "stalactite_ratio": 0.02,
    "material_assets": {
      "floor": "MI_Frostbite_Floor",
      "wall": "MI_Frostbite_Wall",
      "ceiling": "MI_Frostbite_Ceiling"
    }
  },

  "palette": {
    "primary": "#93A7B4",
    "secondary": "#5E7C8C",
    "accent": "#C9DDE6",
    "paper_tone": "#DDE6EA",
    "ink_tone": "cold_sepia",
    "ink_saturation": 0.18,
    "light_temperature": 7200,
    "light_intensity": 0.40,
    "ambient_tint": "#8FA6B4",
    "fog_density": 0.20,
    "fog_color": "#8FA6B4",
    "emissive_ratio": 0.08
  },

  "ecology": {
    "vegetation_weights": { "冰晶簇": 0.55, "地衣苔藓": 0.25, "霜华草": 0.15, "枯藤": 0.05 },
    "vegetation_ban": [],
    "coverage_base": 0.35,
    "coverage_drift": 0.20,
    "coverage_noise_scale": 0.45,
    "vegetation_variants": { "冰晶簇": 6, "地衣苔藓": 4, "霜华草": 3, "枯藤": 3 },
    "vegetation_max_height": 0.9,
    "vegetation_collision": "none"
  },

  "content": {
    "monster_pool": ["frost_shambler", "ice_wraith"],
    "monster_pool_deep": [],
    "density_base": 0.45,
    "density_drift": 0.60,
    "coverage_radius": 6.0,
    "monster_blocking": "none",
    "poi_bias": "shrine",
    "poi_count": [2, 5],
    "boss_floor": false
  },

  "diffusion": {
    "lora_id": "hand_ink_parchment",
    "lora_scale": 0.85,
    "prompt_suffix": "cold blue-grey ice encrusted stone, rime patterns, pale luminous crystal growths, frost-covered rock",
    "negative_extra": ["warm orange glow", "rust stains", "lush green foliage", "sunlight"],
    "controlnet_scales": { "depth": 0.70, "line": 0.55, "normal": 0.40 },
    "wrap_mode": "half_offset",
    "steps": 30,
    "guidance": 6.5,
    "scheduler": "dpmpp_2m_karras"
  },

  "depth_curve": {
    "easing": "smoothstep",
    "keys": [
      { "depth": 0.00, "erosion_bias": 0.15, "coverage": 0.26, "light_intensity": 0.58, "light_temperature": 7200, "fog_density": 0.08, "corridor_width": 3.40, "loop_bias": 0.35, "density": 0.45, "primary": "#A9BAC3", "crystal_share": 0.40, "vine_share": 0.05 },
      { "depth": 0.33, "erosion_bias": 0.21, "coverage": 0.34, "light_intensity": 0.42, "light_temperature": 6600, "fog_density": 0.16, "corridor_width": 3.30, "loop_bias": 0.55, "density": 0.65, "primary": "#9AACB7", "crystal_share": 0.55, "vine_share": 0.05 },
      { "depth": 0.66, "erosion_bias": 0.27, "coverage": 0.42, "light_intensity": 0.26, "light_temperature": 6000, "fog_density": 0.28, "corridor_width": 3.20, "loop_bias": 0.72, "density": 0.85, "primary": "#8B9FAA", "crystal_share": 0.70, "vine_share": 0.08 },
      { "depth": 1.00, "erosion_bias": 0.32, "coverage": 0.52, "light_intensity": 0.12, "light_temperature": 5400, "fog_density": 0.46, "corridor_width": 3.10, "loop_bias": 0.88, "density": 1.05, "primary": "#7C939E", "crystal_share": 0.80, "vine_share": 0.12 }
    ],
    "curve_rules": {
      "erosion_bias": "max",
      "coverage": "monotone_growth",
      "light_intensity": "monotone_decay",
      "light_temperature": "lerp",
      "fog_density": "monotone_growth",
      "corridor_width": "lerp",
      "loop_bias": "monotone_growth",
      "density": "monotone_growth",
      "primary": "lerp_lab",
      "crystal_share": "monotone_growth",
      "vine_share": "monotone_growth",
      "wall_style": "threshold_switch",
      "floor_style": "threshold_switch",
      "monster_pool": "append",
      "edge_freedom": "fixed",
      "coverage_radius": "fixed",
      "corridor_width_min": "fixed",
      "room_min_radius": "fixed"
    },
    "style_switches": [
      { "field": "floor_style", "at_depth": 0.40, "from": "flagstone", "to": "rime_stone" },
      { "field": "floor_style", "at_depth": 0.80, "from": "rime_stone", "to": "ice" },
      { "field": "wall_style", "at_depth": 0.50, "from": "rough_natural", "to": "ice" },
      { "field": "construction.stalactite_ratio", "at_depth": 0.35, "from": 0.02, "to": 0.30 },
      { "field": "construction.stalactite_ratio", "at_depth": 0.80, "from": 0.30, "to": 0.45 }
    ],
    "pool_schedule": [
      { "at_depth": 0.00, "add": ["frost_shambler", "ice_wraith"] },
      { "at_depth": 0.30, "add": ["rime_stalker"] },
      { "at_depth": 0.65, "add": ["hoar_alchemist"] }
    ]
  },

  "identity_invariants": {
    "primary_hue_range": [185, 230],
    "primary_lightness_range": [50, 82],
    "material_class_allowed": {
      "floor": ["flagstone", "rime_stone", "ice"],
      "wall": ["rough_natural", "ice"]
    },
    "dominant_vegetation_min": 0.30,
    "light_temp_range": [5200, 7400],
    "edge_freedom_range": [0.24, 0.32],
    "monster_pool_required": ["frost_shambler"]
  }
}
~~~

### 13.2 塔实例与分支计划

~~~jsonc
{
  "tower_id": "T_FROST_01",
  "tower_seed": 91827364,
  "floor_count": 10,
  "overrides": {
    "morphology.loop_bias": 0.85,
    "content.poi_bias": "shrine",
    "content.poi_count": [3, 6]
  },
  "branch_plan": [
    {
      "branch_id": "f4_vault",
      "parent_floor": 4,
      "kind": "treasure",
      "depth_ratio": 0.333,
      "area_scale": 0.147
    },
    {
      "branch_id": "f6_shop",
      "parent_floor": 6,
      "kind": "shop",
      "depth_ratio": 0.556,
      "area_scale": 0.45
    }
  ]
}
~~~

> area_scale 相对父层面积：F4 = 3400 m² → 支线 500 m²；F6 = 4200 m² → 商店层 1890 m²。

### 13.3 逐层有效参数 · 形态

depth_ratio 由主线层号按 (i-1)/9 得出，支线层继承父层。

| 层 | 分支 | depth | 层种子 | 面积 m² | 语素组合 | 侵蚀 | 走廊宽 | 环路倾向 | 复杂度上限 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| F1 | main | 0.000 | 104827361 | 1800 | 圆厅×1 直廊×2 折廊×1 | 0.150 | 3.40 | 0.350 | 0.35 |
| F2 | main | 0.111 | 55193027 | 2400 | 圆厅×1 直廊×2 折廊×2 | 0.166 | 3.37 | 0.403 | 0.40 |
| F3 | main | 0.222 | 88347610 | 3000 | 椭圆穹室×1 折廊×2 蛇形长厅×1 | 0.195 | 3.33 | 0.500 | 0.48 |
| F4 | main | 0.333 | 31904552 | 3400 | 椭圆穹室×1 蛇形长厅×1 折廊×2 密室×1 | 0.210 | 3.30 | 0.550 | 0.52 |
| F4v | f4_vault | 0.333 | 66271804 | 500 | 密室×1 竖井×1 | 0.210 | 3.30 | 0.150 | 0.30 |
| F5 | main | 0.444 | 22715938 | 3800 | 断裂厅×1 蛇形长厅×2 折廊×2 | 0.227 | 3.27 | 0.597 | 0.56 |
| F6 | main | 0.556 | 74068215 | 4200 | 断裂厅×1 八角厅×1 蛇形长厅×1 折廊×2 | 0.256 | 3.22 | 0.680 | 0.58 |
| F6s | f6_shop | 0.556 | 41826590 | 1890 | 八角厅×1 折廊×2 竖井×1 | 0.256 | 3.22 | 0.200 | 0.32 |
| F7 | main | 0.667 | 19542388 | 4600 | 环形回室×1 蛇形长厅×2 折廊×2 | 0.270 | 3.20 | 0.720 | 0.60 |
| F8 | main | 0.778 | 60931745 | 5000 | 环形回室×1 断裂厅×2 蛇形长厅×1 密室×1 | 0.284 | 3.17 | 0.764 | 0.62 |
| F9 | main | 0.889 | 43290561 | 5400 | 环形回室×1 蛇形长厅×2 密室×2 竖井×1 | 0.307 | 3.13 | 0.840 | 0.64 |
| F10 | main | 1.000 | 86724513 | 6000 | 圆厅×1 环形回室×1 直廊×2 | 0.320 | 3.10 | 0.880 | 0.60 |

说明：

- F6s 商店层是支线，但**仍占据主线深度槽位**，因此主线从 F6 继续到 F7；商店层本身挂在 F6 的一个房间内
- F4v 与 F6s 的环路倾向被压到 0.15~0.20，因为它们是「房间型」支线，不该有大环路
- 复杂度上限随深度上升，但 F10 回落——首领层要开阔，复杂会让 Boss 战变成迷宫

### 13.4 逐层有效参数 · 表现与内容

| 层 | 地面 | 墙面 | 冰锥 | 主色 | 色温 K | 光强 | 雾 | 覆盖度 | 冰晶簇占比 | 枯藤 | 怪密度 | 怪数 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| F1 | flagstone | rough_natural | 0.02 | #A9BAC3 | 7200 | 0.58 | 0.08 | 0.26 | 0.40 | 0.05 | 0.45 | 8 |
| F2 | flagstone | rough_natural | 0.02 | #A4B6C0 | 7042 | 0.538 | 0.101 | 0.281 | 0.440 | 0.050 | 0.50 | 12 |
| F3 | flagstone | rough_natural | 0.02 | #9FB2BC | 6750 | 0.460 | 0.140 | 0.320 | 0.512 | 0.050 | 0.60 | 18 |
| F4 | flagstone | rough_natural | 0.02 | #9AACB7 | 6600 | 0.42 | 0.16 | 0.34 | 0.55 | 0.05 | 0.65 | 22 |
| F4v | flagstone | rough_natural | 0.02 | #9AACB7 | 6600 | 0.42 | 0.16 | 0.34 | 0.55 | 0.05 | 0.65 | 3 |
| F5 | rime_stone | rough_natural | 0.30 | #95A7B3 | 6434 | 0.376 | 0.193 | 0.362 | 0.592 | 0.058 | 0.71 | 27 |
| F6 | rime_stone | ice | 0.30 | #90A3AF | 6142 | 0.298 | 0.252 | 0.401 | 0.665 | 0.073 | 0.80 | 34 |
| F6s | rime_stone | ice | 0.30 | #90A3AF | 6140 | 0.30 | 0.25 | 0.40 | 0.66 | 0.07 | 0.80 | 8 |
| F7 | rime_stone | ice | 0.30 | #8B9FAA | 5999 | 0.260 | 0.280 | 0.420 | 0.700 | 0.080 | 0.85 | 39 |
| F8 | rime_stone | ice | 0.30 | #869BA6 | 5834 | 0.221 | 0.330 | 0.448 | 0.728 | 0.091 | 0.91 | 45 |
| F9 | ice | ice | 0.45 | #8197A2 | 5550 | 0.155 | 0.415 | 0.495 | 0.775 | 0.110 | 1.00 | 54 |
| F10 | ice | ice | 0.45 | #7C939E | 5400 | 0.12 | 0.46 | 0.52 | 0.80 | 0.12 | 0.84 | 50 + Boss |

怪数 = 密度 × 面积 / 100。F10 的密度乘 0.8（首领层降低铺量、改为集中遭遇），另加 Boss 1。F4v 与 F6s 是特殊层，怪只做守卫，数量单独指定。

怪物池演进：

| 深度区间 | 怪物池 |
| --- | --- |
| 0.00~0.29（F1~F3） | frost_shambler, ice_wraith |
| 0.30~0.64（F4~F7） | frost_shambler, ice_wraith, rime_stalker |
| 0.65~1.00（F8~F10） | frost_shambler, ice_wraith, rime_stalker, hoar_alchemist |

### 13.5 两个代表性层的完整 floor 配置

注意两个字段的分工：`morphology.morpheme_weights` 是**主题级固定字段**（描述该主题允许的语素家族与倾向，12 层完全相同）；`morphology.morpheme_plan` 是**逐层抽取结果**（这一层实际用了哪些语素、各几个），由前者按层的语素预算与深度约束抽取得到。

**浅层 F1（入门层）**

~~~jsonc
{
  "floor_index": 1,
  "branch_id": "main",
  "floor_seed": 104827361,
  "depth_ratio": 0.000,
  "effective_params": {
    "morphology": {
      "edge_freedom": 0.28, "erosion_bias": 0.150, "noise_base_freq": 0.8,
      "noise_octaves": 4, "domain_warp": 0.26, "curve_ratio": 0.62,
      "corridor_width_min": 3.0, "corridor_width_max": 4.4,
      "door_width_min": 1.8, "room_min_radius": 2.5,
      "loop_bias": 0.350, "branch_bias": 0.35,
      "cavity_protect_ratio": 0.38, "concavity_round": 0.55,
      "complexity_cap": 0.35, "symmetry_bias": 0.15,
      "morpheme_weights": { "圆厅": 1.00, "椭圆穹室": 0.90, "断裂厅": 0.60, "十字厅": 0.45, "八角厅": 0.40, "蛇形长厅": 0.85, "环形回室": 0.70, "直廊": 0.85, "折廊": 0.65, "竖井": 0.20, "密室": 0.35 },
      "morpheme_plan": { "圆厅": 1, "直廊": 2, "折廊": 1 }
    },
    "construction": {
      "wall_style": "rough_natural", "floor_style": "flagstone",
      "wall_height": 4.5, "wall_thickness": 0.7,
      "pillar_ratio": 0.05, "arch_ratio": 0.10, "rubble_ratio": 0.15,
      "stalactite_ratio": 0.02,
      "material_assets": { "floor": "MI_Frostbite_Floor", "wall": "MI_Frostbite_Wall", "ceiling": "MI_Frostbite_Ceiling" }
    },
    "palette": {
      "primary": "#A9BAC3", "secondary": "#6E8B9A", "accent": "#C9DDE6",
      "paper_tone": "#DDE6EA", "ink_tone": "cold_sepia", "ink_saturation": 0.18,
      "light_temperature": 7200, "light_intensity": 0.58,
      "ambient_tint": "#9DB2BF", "fog_density": 0.08, "fog_color": "#9DB2BF",
      "emissive_ratio": 0.08
    },
    "ecology": {
      "vegetation_weights": { "冰晶簇": 0.40, "地衣苔藓": 0.30, "霜华草": 0.25, "枯藤": 0.05 },
      "coverage_base": 0.26, "coverage_drift": 0.20, "coverage_noise_scale": 0.45,
      "vegetation_max_height": 0.6, "vegetation_collision": "none"
    },
    "content": {
      "monster_pool": ["frost_shambler", "ice_wraith"],
      "density_base": 0.45, "coverage_radius": 6.0, "monster_blocking": "none",
      "poi_bias": "shrine", "poi_count": [3, 6]
    }
  },
  "area_m2": 1800,
  "monster_count": 8,
  "theme_gate": { "passed": true, "notes": [] }
}
~~~

**深层 F9（近底）**

~~~jsonc
{
  "floor_index": 9,
  "branch_id": "main",
  "floor_seed": 43290561,
  "depth_ratio": 0.889,
  "effective_params": {
    "morphology": {
      "edge_freedom": 0.28, "erosion_bias": 0.307, "noise_base_freq": 0.8,
      "noise_octaves": 4, "domain_warp": 0.26, "curve_ratio": 0.62,
      "corridor_width_min": 3.0, "corridor_width_max": 4.4,
      "door_width_min": 1.8, "room_min_radius": 2.5,
      "loop_bias": 0.840, "branch_bias": 0.35,
      "cavity_protect_ratio": 0.38, "concavity_round": 0.55,
      "complexity_cap": 0.64, "symmetry_bias": 0.15,
      "morpheme_weights": { "圆厅": 1.00, "椭圆穹室": 0.90, "断裂厅": 0.60, "十字厅": 0.45, "八角厅": 0.40, "蛇形长厅": 0.85, "环形回室": 0.70, "直廊": 0.85, "折廊": 0.65, "竖井": 0.20, "密室": 0.35 },
      "morpheme_plan": { "环形回室": 1, "蛇形长厅": 2, "密室": 2, "竖井": 1 }
    },
    "construction": {
      "wall_style": "ice", "floor_style": "ice",
      "wall_height": 4.5, "wall_thickness": 0.7,
      "pillar_ratio": 0.05, "arch_ratio": 0.10, "rubble_ratio": 0.15,
      "stalactite_ratio": 0.45,
      "material_assets": { "floor": "MI_Frostbite_Floor", "wall": "MI_Frostbite_Wall", "ceiling": "MI_Frostbite_Ceiling" }
    },
    "palette": {
      "primary": "#8197A2", "secondary": "#4A6474", "accent": "#C9DDE6",
      "paper_tone": "#CFDCE2", "ink_tone": "cold_sepia", "ink_saturation": 0.18,
      "light_temperature": 5550, "light_intensity": 0.155,
      "ambient_tint": "#6E8896", "fog_density": 0.415, "fog_color": "#6E8896",
      "emissive_ratio": 0.14
    },
    "ecology": {
      "vegetation_weights": { "冰晶簇": 0.775, "地衣苔藓": 0.098, "霜华草": 0.018, "枯藤": 0.110 },
      "coverage_base": 0.495, "coverage_drift": 0.20, "coverage_noise_scale": 0.45,
      "vegetation_max_height": 0.9, "vegetation_collision": "none"
    },
    "content": {
      "monster_pool": ["frost_shambler", "ice_wraith", "rime_stalker", "hoar_alchemist"],
      "density_base": 1.00, "coverage_radius": 6.0, "monster_blocking": "none",
      "poi_bias": "shrine", "poi_count": [3, 6]
    }
  },
  "area_m2": 5400,
  "monster_count": 54,
  "theme_gate": { "passed": true, "notes": [] }
}
~~~

注意 F1 与 F9 之间**没有变**的字段：edge_freedom、noise_base_freq、noise_octaves、domain_warp、curve_ratio、净宽约束、coverage_radius、material_assets 命名、ink_tone。这些是主题身份的地基，它们在全部 12 层里完全一致。

### 13.6 跨层一致性自检

把 §7.2 的门禁实际跑一遍这份配置：

| 检查 | 实测 | 结论 |
| --- | --- | --- |
| 材质族一致 | 地面 ∈ {flagstone, rime_stone, ice}，墙面 ∈ {rough_natural, ice}，全部在白名单内；白名单家族覆盖 12/12 层 | 通过 |
| 逐层色准 | 每层主色与曲线期望值完全一致（按构造生成），ΔE = 0 | 通过 |
| 漂移幅度 | 实测跨层主色从 #A9BAC3 到 #7C939E，Lab ΔE ≈ 19，与声明漂移一致（比值 1.00） | 通过 |
| 边缘规整度 | edge_freedom 为 fixed 字段，12 层均为 0.28，曲折度离散度 ≈ 0 | 通过 |
| 语素族一致 | 各层语素均 ⊆ 主题 morpheme_weights 支持集；各层权重向量到主题基准的距离 ≤ 0.18 | 通过 |
| 逐层光照色准 | 各层色温与期望值一致，偏差 0 K | 通过 |
| 漂移方向正确 | 侵蚀 0.150→0.320 ↑，覆盖度 0.26→0.52 ↑，光强 0.58→0.12 ↓，雾 0.08→0.46 ↑，密度 0.45→1.00 ↑ | 通过 |
| 身份不变量 | 主色相实测 199~201° ∈ [185,230]；明度 ∈ [50,82]；优势植被 ≥ 0.40 ≥ 0.30；色温 ∈ [5200,7400]；edge_freedom ∈ [0.24,0.32]；怪物池始终含 frost_shambler | 通过 |

### 13.7 这个示例暴露的两条门禁修正

实算过程中发现原 §7.2 的两条规则在真实配置下会误判，已在 §7.2 中修正，此处记录原因：

**修正一：调色板跨层比较不能用固定阈值。**
原本写「各层主色最大 ΔE ≤ 8」。但本示例声明的深度漂移本身就是 ΔE ≈ 19——**漂移越大越符合主题设计**，用固定阈值会把设计正确的配置判为失败。正确做法是拆成两条：逐层色准（对该层深度的期望色）与漂移幅度（实测漂移 vs 声明漂移的比值 ≤ 1.3）。

**修正二：语素一致性不能是各层互比。**
原本写「各层语素分布距离 ≤ 阈值」。但深度本来就应改变语素倾向（F1 是圆厅直廊，F9 是环形回室蛇形长厅），各层互比会误判。正确做法是各层语素与**主题基准权重**比较，并且各层语素必须 ⊆ 主题允许族。

这两条修正的共性：**凡是「允许随深度变化」的量，跨层门禁都必须与主题声明的漂移曲线比较，而不是用一个静态阈值两两比较。**

### 13.8 逐层的观感差异

设计意图上，12 层应当读起来是「同一个塔的不同层」：

| 层 | 观感 |
| --- | --- |
| F1 | 规整石板前厅，墙面覆薄霜，光线充足，冰晶簇零星点缀。玩家能看清路。 |
| F2 | 同为石板，但多了几段折廊，霜华草开始成片，地面泛出淡蓝。 |
| F3 | 椭圆穹室出现，蛇形长厅首次登场，开始有被"通道拉长"的压迫感。 |
| F4 | 密室入口出现，冰晶簇密度显著上升；墙仍是覆霜岩壁，但接缝更乱。 |
| F4v | 宝藏密室，小、封闭、冰晶簇挤满四壁，光几乎全靠晶体自发光。 |
| F5 | 地面换成霜石板，墙面开始挂冰锥，雾变浓，怪物种类增加。 |
| F6 | 墙面正式转为冰壁，八角厅出现；商店层是这一层唯一的暖光房间。 |
| F6s | 商店层：八角厅，四周环绕一圈摊位式壁龛，冰壁反光，但光比主层暖 400K。 |
| F7 | 环形回室登场，环路明显，绕圈路线出现；地面裂缝里全是冰晶。 |
| F8 | 断裂厅变多，空间开始不对称；出现第二只 hoar_alchemist。 |
| F9 | 纯冰地面与冰壁，浓雾，灯光只剩晶体自发光，枯藤从天花板垂下。 |
| F10 | 首领层：大圆厅开阔，冰锥密布，雾最浓但中央被清空——Boss 的战场。 |

贯穿全部 12 层的**恒定识别线索**：冷蓝灰主色、冰晶簇作为优势植被、霜白 / 灰蓝的墨色基调、覆霜岩与冰的材质家族。变化的只有深浅、繁密、破损程度与光照。

---

## 附录 A　术语

| 术语 | 含义 |
| --- | --- |
| ThemeSpec | 主题的结构化参数描述 |
| 强特征 | 一眼可辨、且绑定可自动判定指标的主题特征 |
| 弱特征 | 辅助氛围、可由人工评审的特征 |
| 边缘自由度 edge_freedom | 控制洞腔可外扩程度的单一旋钮，在几何砌筑与有机洞窟之间连续过渡 |
| 深度漂移 | 同一主题下，随层深增加的参数变化路径 |
| 身份不变量 | 任何层都不得违反的主题条件 |
| 有效参数 effective_params | 主题基础值与深度漂移、随机抖动合成后的最终生效参数 |

## 附录 B　参考资料

- 地形主题化生成的通用做法：见地形生成中的 biome / climate 参数化思路
- 域扭曲噪声（domain warping）：Inigo Quilez 的 fBm 与 domain warping 形式
- 材质参数化与材质实例族：Unreal Engine 的 Material Instance 与 Material Function 体系
- 跨资产一致性校验：可参考资产管线的 lint 规则设计

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：定义 ThemeSpec 结构、主题适配器、边缘自由度、深度漂移、种子派生、跨层门禁与素材策略 | — |
| v1.1 | 2026-12-21 | 补齐 ThemeSpec 参数字典（§2.4~§2.7，约 80 个字段）；新增 §13 霜噬之塔完整配置示例与 12 层逐层配置；修正 §7.2 的两条跨层门禁规则 | — |
