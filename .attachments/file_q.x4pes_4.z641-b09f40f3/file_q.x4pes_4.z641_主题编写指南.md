
---

# 主题编写指南

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.0 |
| 日期 | 2026-12-21 |
| 状态 | 已评审 |
| 适用对象 | 编写 / 修改主题 spec 的人（TA 或策划） |
| 配套文档 | 《塔主题体系设计》v1.1（参数字典 §2.4）、《接口文档》v1.0（§3.4 主题接口）、《测试规范与用例规格》v1.2（§3.4 用例） |

---

## 0. 主题是什么

一个主题 = **一个模板**，描述"这一类塔长什么样"。塔是主题的**实例**。

| 是 | 不是 |
| --- | --- |
| 一组结构化参数 | 一句提示词 |
| 可被多个塔复用 | 一个塔的专属设置 |
| 跨层不变的身份 + 跨层变化的漂移 | 每层的独立配置 |
| 可被校验、可被门禁判定 | 靠人眼感觉 |

**主题不负责**：具体某个位置长什么样（那是 seed 决定的）、某层有多少怪（深度漂移 + 层面积决定）、塔的物理位置（那是大地图分支的事）。

---

## 1. 新增主题的五步

| 步 | 动作 | 产出 |
| --- | --- | --- |
| 1 | 选定**一个强特征**与**一至两个弱特征** | 一句话，如"强特征=冷蓝灰地面主色；弱特征=冰晶簇植被、冷光源" |
| 2 | 填 morphology 组，确定 `edge_freedom` | 见 §3.1 的对照表 |
| 3 | 填 construction / palette / ecology / content 组 | 见 §3.2~§3.5 |
| 4 | 排 4 个深度关键帧，写 curve_rules | 见 §3.6 |
| 5 | 写 identity_invariants，跑校验与盲评 | 见 §3.7、§4、§5 |

---

## 2. 最小可用 spec

只想跑通链路时，这份就够：

~~~jsonc
{
  "id": "mytheme",
  "display_name": "我的塔",
  "version": 1,
  "morphology": {
    "edge_freedom": 0.15,
    "morpheme_weights": { "圆厅": 1.0, "直廊": 0.8, "折廊": 0.6 }
  },
  "palette": {
    "primary": "#8A8378",
    "secondary": "#5C574F",
    "accent": "#C6BFB2",
    "light_temperature": 4200,
    "light_intensity": 0.40,
    "fog_density": 0.15
  },
  "ecology": {
    "vegetation_weights": { "地衣苔藓": 0.6, "枯藤": 0.4 },
    "coverage_base": 0.30
  },
  "content": {
    "monster_pool": ["grunt_a"],
    "density_base": 0.50,
    "coverage_radius": 6.0
  },
  "depth_curve": { "keys": [], "easing": "smoothstep" },
  "identity_invariants": { "primary_hue_range": [20, 60] }
}
~~~

**注意**：最小 spec 缺省了 depth_curve.keys，此时所有深度共用同一组参数，主题仍成立，只是没有深度层次。正式主题必须补齐。

---

## 3. 逐组填写指引

### 3.1 morphology —— 形态性格

**`edge_freedom` 是主题的第一主旋钮**，它决定边界有多"野"。取值对照：

| 值 | 边界观感 | 题材参考 | 后果 |
| --- | --- | --- | --- |
| 0.03~0.08 | 近乎直边多边形，洞腔严格贴合原型 | 人工砌筑、机械造物、砖石堡垒 | 语素性格最强，几何最规整 |
| 0.12~0.20 | 轻微起伏，仍读得出原型 | 粗石砌筑、旧木构、废墟 | 平衡点，多数题材落这里 |
| 0.24~0.32 | 洞腔明显外扩，原型只给位置与规模 | 天然洞窟、侵蚀岩体、冰雪溶洞 | 有机感强，语素性格变弱 |
| 0.34~0.40 | 洞腔主导，原型近乎只是占位 | 血肉、异变、腐败、黏液 | 完全失控，慎用 |

**选值方法**：先看这个塔是"人造的"还是"长出来的"。人造取 0.05~0.15，长出来取 0.22~0.35。

其余字段：

| 字段 | 怎么定 |
| --- | --- |
| `erosion_bias` | 0.15~0.35。天然题材取高，人造取低。与 `edge_freedom` 同向但不是同义 |
| `noise_base_freq` | 0.5~2.0。低频 = 大块起伏；高频 = 碎裂纹理 |
| `domain_warp` | 0~0.4。> 0.25 才有明显的"侵蚀感"而非"团块感" |
| `corridor_width_min/max` | 人造取宽（4.0/5.0），逼仄题材取窄（3.0/3.6） |
| `loop_bias` | 0~1。迷宫感取高（0.7+），开阔取低（0.3 以下） |
| `morpheme_weights` | 主题**允许**的语素家族与倾向。注意权重是相对值，不需归一化，但总和不应出现极端悬殊 |
| `cavity_protect_ratio` | 0.25~0.60。太低会让洞腔吃掉接入点 |
| `concavity_round` | 0~1。**建议不低于 0.4**，否则尖凹角会导致怪物堆叠与导航异常 |

### 3.2 construction —— 怎么造出来的

| 字段 | 说明 |
| --- | --- |
| `wall_style` / `floor_style` | 从枚举里选。这是**大类**，具体贴图由材质实例提供 |
| `stalactite_ratio` | 天然洞 0.25~0.45，人造 0~0.05。是"是否天然"的最直观信号 |
| `pillar_ratio` / `arch_ratio` | 人造建筑才高；天然 0~0.05 |
| `rubble_ratio` | 废墟题材 0.2~0.35，完好的塔 0~0.05 |
| `material_assets` | 材质实例名，命名必须为 `MI_<ThemeId>_<Surface>` |

**一致性检查**：`stalactite_ratio` 与 `edge_freedom` 必须同向。两者矛盾时观感会极其别扭（规整的洞里挂着钟乳石，或野地里砌着笔直的墙）。

### 3.3 palette —— 颜色

取色规则：

| 项 | 规则 |
| --- | --- |
| `primary` | 地面主色。取**大面积低频**区域的实际颜色，不要取高光色 |
| `secondary` | 阴影 / 坡面色。比 primary 暗 20~30 L*，色相偏移不超过 15° |
| `accent` | 强调色（边界线、符号、装饰）。比 primary 亮，是画面里唯一的高饱和点 |
| 饱和度 | 全部 S ≤ 25%。这是羊皮纸 / 古地图质感的底线 |
| `light_temperature` | 与主色色温**相反**：冷蓝地面配冷光（7200K），暖黄地面配暖光（3400K）。同向会显得脏 |
| `fog_color` | 不填则取 secondary |

**强特征应该绑在 primary 上**——它是面积最大、最容易被自动判定的量。

### 3.4 ecology —— 植被

| 字段 | 规则 |
| --- | --- |
| `vegetation_weights` | 主题的核心植被必须给到 ≥ 0.4，否则它不会成为识别特征 |
| `coverage_base` | 0.20~0.55。越高越"jungle"，越低越"荒芜" |
| `vegetation_collision` | **必须 `none`**。这是"玩家可通过"在数据侧的落点，不可改 |
| `vegetation_max_height` | 0.4~1.2 m。超过 1.2 m 会遮挡视线但仍不阻挡 |

**深度方向**：若希望越深植被越茂密，在深度曲线里给 `coverage` 设递增关键帧；若希望越深越荒芜（被啃噬、被烧尽），则递减。

### 3.5 content —— 内容

| 字段 | 规则 |
| --- | --- |
| `monster_pool` | 至少 2 种。**每种怪必须有强特征关联**（霜塔配冰怪，肉塔配血肉怪） |
| `density_base` | 0.30~0.60 只/100 m²。真正的密度由深度曲线叠加 |
| `coverage_radius` | 4~8 m。越小越严格（每处都有怪），越大越宽松 |
| `poi_bias` | 与主题叙事一致：神殿 / 工坊 / 墓室 / 机械 / 宝藏 |
| `monster_blocking` | `none` 或 `soft`。默认 `none` |

### 3.6 depth_curve —— 深度层次

**必须排 4 个关键帧**，深度分别为 0、约 0.33、约 0.66、1。

三种曲线原型：

| 原型 | 特征 | 适合 |
| --- | --- | --- |
| **平稳** | 各参数线性缓变 | 主题本身不强调深度差异 |
| **加速崩解** | 浅层几乎不变，深层骤变 | 深渊、腐化、异变题材 |
| **早熟** | 浅层就有明显特征，越深只是加量 | 冰塔、锈塔这类"从一开始就是那样" |

关键帧里**必须**包含的量：

| 量 | 说明 |
| --- | --- |
| `erosion_bias` | 递增 |
| `coverage` | 递增或递减（看你想要"越深越荒"还是"越深越茂"） |
| `light_intensity` | 递减 |
| `light_temperature` | 单调（往冷或往暖，不能来回） |
| `fog_density` | 递增 |
| `primary` | 缓慢变暗（同色相） |
| `density` | 递增 |

**curve_rules 必设 `fixed` 的字段**：`edge_freedom`、`coverage_radius`、`corridor_width_min`、`room_min_radius`。这些是身份地基，一旦漂移，跨层门禁会持续报警。

**风格切换**用 `style_switches`，在关键帧之外单独声明：

~~~jsonc
"style_switches": [
  { "field": "floor_style", "at_depth": 0.40, "from": "flagstone", "to": "rime_stone" },
  { "field": "wall_style",  "at_depth": 0.50, "from": "rough_natural", "to": "ice" }
]
~~~

`from` 必须等于当前 base 值，否则校验报错。

### 3.7 identity_invariants —— 可判定的身份

**规则：每条不变量都必须能被自动判定。** 写不出判定方法的，就不是不变量，是期望。

| 不变量 | 怎么取区间 |
| --- | --- |
| `primary_hue_range` | 取 primary 与最深一档 primary 的色相区间，再向外各放 10° |
| `primary_lightness_range` | 取 primary 的 L* 到最深一档的 L*，再各放 5 |
| `material_class_allowed` | 列出 floor 与 wall 的允许大类，来自 style_switches 的取值域 |
| `dominant_vegetation_min` | 取优势植被在最深一档的占比，再降 0.10 作为下限 |
| `light_temp_range` | 取色温首末值，再各放 300K |
| `edge_freedom_range` | 取 edge_freedom ± 0.04 |
| `monster_pool_required` | 至少写一种任何层都必须有的基础怪 |

---

## 4. 十个常见错误

| # | 错误 | 后果 |
| --- | --- | --- |
| 1 | 把主题写成提示词 | 无法校验、无法跨层保证、无法派生 |
| 2 | `edge_freedom` 与 `stalactite_ratio` 不同向 | 观感极度别扭 |
| 3 | 色温与主色同向 | 画面发脏 |
| 4 | 把深度差异塞进 `morpheme_weights` 而非 depth_curve | 层间一致性门禁持续报警 |
| 5 | `vegetation_collision` 设成非 none | 直接违反"玩家可通过" |
| 6 | 深度曲线只有 2 个关键帧 | 深度层次是折线，观感突兀 |
| 7 | `primary` 取高光色而非地面实际色 | 身份不变量区间取错，门禁失效 |
| 8 | 强度特征没有绑到可判定指标 | 门禁形同虚设 |
| 9 | `fixed` 字段被放进深度曲线 | 身份漂移，跨层门禁失败 |
| 10 | 换了 LoRA 却没升主题版本 | 旧塔不可复现 |

---

## 5. 提交前检查清单

~~~markdown
- [ ] spec 通过三级校验（结构 / 范围 / 自洽），零 issue
- [ ] edge_freedom 与 stalactite_ratio 同向
- [ ] 色温与主色色温相反
- [ ] depth_curve 有 4 个关键帧，含 7 个必备量
- [ ] curve_rules 中 4 个 fixed 字段已设
- [ ] style_switches 的 from 值与 base 值一致
- [ ] identity_invariants 每条都有明确的自动判定方法
- [ ] 优势植被权重 ≥ 0.4
- [ ] vegetation_collision = none
- [ ] monster_blocking = none 或 soft
- [ ] 同主题 12 层的跨层门禁全部通过
- [ ] 单层身份不变量全部通过
- [ ] 盲评：Q2「像同一个塔的不同层」一致率 ≥ 80%
- [ ] 盲评：Q3「能认出这是哪个主题」正确率 ≥ 70%
- [ ] 已写入《塔主题体系设计》或主题库目录
- [ ] manifest 中记录了主题版本与 sha256
~~~

---

## 6. 派生主题

不要从零写新主题，用 fork：

1. 复制父主题的 spec，改 `parent_id` 与 `id`，`version` 归 1
2. 只改三到五个字段：通常是 `edge_freedom`、`palette`、`vegetation_weights`、`diffusion.prompt_suffix`
3. **不要**改动 `curve_rules` 中的 `fixed` 列表
4. 重新排 4 个关键帧（继承父主题的形状，只平移数值）
5. 重算身份不变量区间
6. 跑 §5 清单

派生主题的盲评里，评审者**不应该**能分辨出它与父主题的关系（除非刻意设计为"明显的姊妹主题"）。

---

## 7. 版本

| 变更 | 是否升主题版本 |
| --- | --- |
| 改 `display_name` | 否 |
| 改任一参与生成的字段 | **是** |
| 改身份不变量区间 | **是**（会影响门禁判定） |
| 只改 `diffusion.prompt_suffix` | **是**（影响平面图外观） |
| 新增一个可选字段且默认不生效 | 否 |

版本一旦发布即冻结。已发布的塔记录了主题的 sha256，改主题不会影响它们。

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：新增主题五步流程、最小可用 spec、九组字段填写指引、三种深度曲线原型、身份不变量写法、十个常见错误、提交检查清单、派生主题流程、版本规则 | — |
