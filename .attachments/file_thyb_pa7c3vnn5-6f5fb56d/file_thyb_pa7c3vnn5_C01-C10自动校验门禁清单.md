# C-01～C-10 自动校验门禁清单

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.2 |
| 日期 | 2026-12-21 |
| 状态 | 已评审 |
| 依据 | 《塔与层的内容规格》v1.2 §13、《策划回填表 · 塔与层的内容规格》v1.1 |
| 配套机读定义 | `Samples/content_spec_gates.json`（55 条，可直接驱动校验器） |
| 契约复用 | 《接口文档》§3.9 `Issue` / `Gate`；《CI 流水线设计》§5.3 退出码 |

---

## 0. 定位

本清单把 C-01~C-10 的回填要求翻译成**可自动判定的门禁**，每条给出：判据、阻断级别、所需回填字段、对应用例编号与反例构造。

> **它不引入新契约。** 判据一律复用《接口文档》§3.9 已有的 `Issue`（`code` / `severity` / `message` / `subject` / `detail`）与 `Gate`（`code` / `check()`）结构；阻断语义复用《CI 流水线设计》§5.3 的退出码表。

---

## 1. 执行模型

### 1.1 三个执行阶段

| 阶段 | 含义 | 依赖回填 | 执行时机 | 现在能跑吗 |
| --- | --- | --- | --- | --- |
| **A** 静态结构 | 文件可解析、schema 正确、引用完整、结构自洽 | 否 | P0 提交期 | **能** |
| **B** 回填语义 | C-01~C-10 回填后的取值合法性与跨字段一致性 | 是 | P0 提交期（字段已回填才生效） | 字段为 null 时全部 SKIP |
| **C** 产物一致性 | 需要跑生成器才能判定的比例与禁忌检查 | 部分 | P1 合并后 / P2 夜间 | 需先有回填 |

**关键**：阶段 B 的门禁在字段未回填时**必须 SKIP，不能判失败**。否则策划还没开始填，CI 就已经红了。

### 1.2 SKIP 语义

| 项 | 规则 |
| --- | --- |
| 触发 | 门禁的 `required_fields` 中**任一**字段在目标文件里为 `null` 或路径不存在 |
| 行为 | 不产生 Issue，计为 **SKIP** |
| **空容器默认算未回填** | 所需字段解析后为空数组或空对象（如 `taboos`、`poi_drop_map`）→ **触发 SKIP**。例外：`empty_is_skip: false` 的门禁（CS-A13 / CS-B34）表示“空实例即无检查项”，按空真判定通过 |
| **部分实例已填** | 通配路径下部分实例为 `null` 时：`require_all_instances: true`（默认）→ SKIP；置 `false`（CS-A15，只检查支线层）→ 只要有任一实例已填即判定 |
| **外部依赖缺失** | 依赖主题库 / tier 名册 / 掉落池名册 / 生成产物但未提供 → SKIP，理由写明缺哪一项（Q-01 / Q-02） |
| 报告 | SKIP 数必须进报告，并按 C 项分组统计（见 §5） |
| 禁止 | **不得**把 SKIP 当作通过——SKIP 只表示“还没填”，不表示“填对了” |

### 1.3 阻断级别

| 级别 | Issue.severity | CI 退出码 | 含义 |
| --- | --- | --- | --- |
| **阻断** | `blocking` | **2** | 违反即阻断合并（阶段 A/B 在 P0，阶段 C 在 P1） |
| **告警** | `warning` | 0 | 记录并告警，不阻断 |
| **仅报告** | 不产生 Issue | 0 | 纯统计型，计入门禁报告 |

> **注意**：《接口文档》§3.9 的 `Issue.severity` 只有 `blocking` 与 `warning` 两个取值，且标注为 **S（稳定）** 级别。本清单不新增第三级——需要“只记录”的检查走 `warning` 并用 `code` 前缀区分，或干脆不产生 Issue 只写报告。

### 1.4 门禁代码与用例编号

| 项 | 规则 |
| --- | --- |
| 门禁 code | `CS-` + 阶段字母（A/B/C）+ 两位序号，全局唯一 |
| 用例编号 | `CNT-` + 三位序号，**与本清单的行序一一对应**（清单固定排序：阶段 A → B → C，门禁 code 升序） |
| 前缀新增 | `CNT`（content spec）需加入《测试规范与用例规格》§2.1 的模块前缀表 —— **这是一项待同步动作** |

### 1.5 流水线归属

| 阶段 | 流水线 | 失败行为 |
| --- | --- | --- |
| A + B | **P0 提交期** | 退出码 2 → 阻断合并 |
| C | **P1 合并后** | 退出码 2 → 阻断发布 |
| 全量统计 | **P2 夜间** | 不阻断，产出报告并告警 |

---

## 2. 门禁清单

### 2.1 阶段 A · 静态结构（16 条）

> 这 16 条**不依赖任何回填**，是当前唯一有实际约束力的部分。

| 门禁 | 名称 | 阻断级别 | 关联 C 项 | 所需回填字段 | 判据 | 用例 | 反例 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| CS-A01 | 文件可解析 | 阻断 | — | — | JSON 可解析；UTF-8 无 BOM；缩进 2 空格 | CNT-001 / UT | 写入截断的 JSON |
| CS-A02 | schema 正确 | 阻断 | — | `schema` | schema == "mapgen.content/1.0" | CNT-002 / UT | 改成 "mapgen.content/9.9" |
| CS-A03 | 主题引用可解析 | 阻断 | — | `theme_id`、`theme_version` | 主题库中存在该 theme_id + theme_version | CNT-003 / UT | 写一个不存在的 theme_id |
| CS-A04 | 塔标识与文件名一致 | 阻断 | — | `tower_id` | 匹配 ^T_[A-Za-z0-9]+_\d{2}$ 且与文件名中的 tower_id 一致 | CNT-004 / UT | tower_id 与文件名不一致 |
| CS-A05 | 必填结构字段非 null | 阻断 | — | `tower_id`、`theme_id`、`theme_version`、`tower_seed`、`floor_count`、`floors` | 上述字段均非 null，且 floors 非空数组 | CNT-005 / UT | 删掉 floor_count |
| CS-A06 | 层数一致 | 阻断 | — | `floor_count`、`branch_plan`、`floors` | len(floors) == floor_count + len(branch_plan) | CNT-006 / UT | floor_count 写 10 但只给 11 层 |
| CS-A07 | 层类型合法 | 阻断 | — | `floors[].layer_type` | ∈ {normal, branch, shop, mechanism, boss, teleport} | CNT-007 / UT | layer_type 写成 "boss_level" |
| CS-A08 | 层角色合法 | 阻断 | — | `floors[].layer_role` | ∈ {entry, transition, dense, pressure, reward, service, mechanism, secret, boss} | CNT-008 / UT | layer_role 写成 "final" |
| CS-A09 | 角色完备性 | 阻断 | — | `floors[].layer_role` | 恰好 1 个 entry、恰好 1 个 boss、至少 1 个 transition | CNT-009 / UT | 出现两个 boss 层 |
| CS-A10 | 支线结构自洽 | 阻断 | — | `branch_plan`、`floors[].branch_id` | parent_floor 存在；branch_id 唯一；每个 branch_plan 项在 floors 中恰有一层且 branch_id 对应 | CNT-010 / UT | branch_plan 声明 f9_x 但 floors 里没有 |
| CS-A11 | 语素子集 | 阻断 | — | `floors[]._effective_morpheme_plan` | 各层 morpheme_plan 的键 ⊆ 主题 morpheme_weights 的支持集 | CNT-011 / UT | 写入 "大圆厅" 这类不在语素库的 id |
| CS-A12 | 断言 kind 合法 | 阻断 | — | `floors[].assertions[].kind` | ∈ 《塔与层的内容规格》§4.3 的 14 种封闭集合 | CNT-012 / UT | kind 写成 "poi_looks_nice" |
| CS-A13 | POI 类型合法 | 阻断 | — | `floors[].poi_profile.bias`、`floors[].poi_profile.forced[].type` | ∈ 《符号库设计规范》§4.2 的 10 类地物符号 | CNT-013 / UT | bias 写成 "campfire" |
| CS-A14 | 覆盖半径合法 | 阻断 | — | `floors[].monster_profile.coverage_radius_m` | > 0 且 ≤ 12 m（超出会让覆盖门禁形同虚设） | CNT-014 / UT | 写成 50 |
| CS-A15 | 计数一致性 | 告警 | — | `floors[].monster_profile.count_override`、`floors[].monster_profile.density_base`、`floors[].area_m2` | 支线层 count_override 不得超过其父层密度推算值的一半（守卫层不应比主线更密） | CNT-015 / UT | 把 F6s 的 count_override 改成 30 |
| CS-A16 | 断言可执行映射 | 告警 | — | `floors[].assertions[]` | 每条断言都能映射到《测试规范与用例规格》中的一条用例；映射不到则报 warning | CNT-016 / UT | 加一条没有对应用例的断言 |

### 2.2 阶段 B · 回填语义（37 条，按 C 项分组；含随 C 项归组的 2 条阶段 C 门禁，全节共 39 行）

#### C-01　塔名与叙事定位（3 条）

| 门禁 | 名称 | 阻断级别 | 关联 C 项 | 所需回填字段 | 判据 | 用例 | 反例 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| CS-B01 | 塔名规范 | 阻断 | C-01 | `tower.display_name` | 非空；≤ 12 字（字数口径见 length_rule）；不得为纯类型词（塔/关卡/地牢/副本 去掉后须剩实义词）；塔内唯一 | CNT-017 / UT | display_name 写 "塔" |
| CS-B02 | 副标题长度 | 告警 | C-01 | `tower.epithet` | 非 null 时 ≤ 16 字（字数口径见 length_rule） | CNT-018 / UT | epithet 写 30 字 |
| CS-B03 | 定位句长度 | 告警 | C-01 | `tower.narrative.one_line` | ≤ 40 字（字数口径见 length_rule） | CNT-019 / UT | one_line 写 80 字 |

#### C-02　难度定位与强度倍率（4 条）

| 门禁 | 名称 | 阻断级别 | 关联 C 项 | 所需回填字段 | 判据 | 用例 | 反例 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| CS-B04 | 难度带枚举 | 阻断 | C-02 | `tower.difficulty_band` | ∈ {early, mid, late, endgame} | CNT-020 / UT | 写成 "medium" |
| CS-B05 | 倍率范围 | 阻断 | C-02 | `tower.power_index`、`tower.monster_scale`、`tower.reward_scale` | 三者均 ∈ [0.5, 2.0] | CNT-021 / UT | power_index 写 5.0 |
| CS-B06 | 倍率分工 | 告警 | C-02 | `tower.power_index`、`tower.reward_scale` | 不得同时 > 1.5（避免出现既最难又最赚的无解塔） | CNT-022 / UT | 两个都写 2.0 |
| CS-B07 | 同区域难度分带 | 告警 | C-02 | `world_anchor.region_id`、`tower.difficulty_band` | 同一 region 内多塔的 difficulty_band 至少覆盖 2 个不同取值 | CNT-023 / UT | 同区域三座塔全写 mid |

#### C-03　怪物强度档（4 条）

| 门禁 | 名称 | 阻断级别 | 关联 C 项 | 所需回填字段 | 判据 | 用例 | 反例 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| CS-B08 | 怪物 tier 名册 | 阻断 | C-03 | `floors[].monster_profile.pool` | 塔内出现的每个 monster id 都在全局 tier 名册中有定义 | CNT-024 / UT | 池里放一个名册外的 id |
| CS-B09 | 层强度带覆盖 | 阻断 | C-03 | `floors[].monster_profile.strength_tier`、`floors[].monster_profile.tier_band` | 该层实际出现的每个怪的 tier ∈ 该层 tier_band | CNT-025 / UT | F9 出现 t5 但 band 是 t1~t3 |
| CS-B10 | 强度带单调 | 告警 | C-03 | `floors[].monster_profile.tier_band` | 随深度，tier_band 的上界不得下降 | CNT-026 / UT | F8 band t1~t4，F9 band t1~t3 |
| CS-B11 | 底层怪恒在 | 阻断 | C-03 | `floors[].monster_profile.pool` | 每层池均含主题身份不变量声明的底层怪（霜噬之塔为 frost_shambler） | CNT-027 / GT | 从 F5 的池里删掉底层怪 |

#### C-04　精英怪规则（3 条）

| 门禁 | 名称 | 阻断级别 | 关联 C 项 | 所需回填字段 | 判据 | 用例 | 反例 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| CS-B12 | 精英占比范围 | 阻断 | C-04 | `floors[].monster_profile.elite_ratio` | ∈ [0, 0.20] | CNT-028 / UT | 写 0.5 |
| CS-B13 | 精英规则存在 | 阻断 | C-04 | `floors[].monster_profile.elite_ratio`、`floors[].monster_profile.elite_rule` | elite_ratio > 0 的层必须给出非空 elite_rule | CNT-029 / UT | ratio 写 0.1 但 rule 为空 |
| CS-C01 | 实际精英比例 | 告警 | C-04 | `floors[].monster_profile.elite_ratio` | 产物中实际精英数 / 总怪数 与声明偏差 ≤ 15% | CNT-054 / RT | 注入 elite_ratio=0.2 但生成结果为 0 |

#### C-05　奖励基线与价值曲线（6 条）

| 门禁 | 名称 | 阻断级别 | 关联 C 项 | 所需回填字段 | 判据 | 用例 | 反例 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| CS-B14 | 奖励曲线结构合法 | 阻断 | C-05 | `tower.reward_curve.curve` | curve.kind ∈ {linear, smoothstep, stepped, custom}；linear/smoothstep 需有 start/end，stepped 需有 steps，custom 需有 points | CNT-030 / UT | kind 写成 "exponential" |
| CS-B15 | 奖励单调 | 阻断 | C-05 | `floors[].reward_profile.budget`、`floors[].floor_index` | 逐层 budget 随深度单调不减 | CNT-031 / UT | F8 的 budget 比 F7 低 |
| CS-B16 | 奖励与曲线一致 | 阻断 | C-05 | `floors[].reward_profile.budget`、`tower.reward_curve.curve`、`tower.reward_curve.base_value` | budget 与 curve 推算值偏差 ≤ 20% | CNT-032 / UT | base_value 改 3 倍但 budget 不动 |
| CS-B17 | 奖励层非空 | 阻断 | C-05/C-07 | `floors[].reward_profile.kind`、`floors[].reward_profile.budget` | reward_profile.kind ≠ "none" 的层 budget > 0 | CNT-033 / UT | kind 写 standard 而 budget 为 0 |
| CS-B18 | 难度—奖励同向 | 告警 | C-05 | `floors[].reward_profile.budget`、`floors[].monster_profile.density_base` | 更深的层 budget 不得低于更浅的层 | CNT-034 / UT | F9 的 budget 低于 F8 |
| CS-B19 | 奖励档有效 | 阻断 | C-05/C-07 | `floors[].reward_profile.tier`、`tower.pool_tags` | tier 非空，且属于全局奖励档位名册 | CNT-035 / UT | tier 写 "gold_plus" |

#### C-06　商店价格带与库存（2 条）

| 门禁 | 名称 | 阻断级别 | 关联 C 项 | 所需回填字段 | 判据 | 用例 | 反例 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| CS-B20 | 商店层三件套 | 阻断 | C-06 | `floors[].reward_profile.price_band`、`floors[].reward_profile.stock_count`、`floors[].reward_profile.restock` | layer_role = service 的层：price_band > 0、stock_count ≥ 1、restock 为 bool | CNT-036 / UT | 商店层 price_band 为 null |
| CS-B21 | 同塔商店递增 | 告警 | C-06 | `floors[].reward_profile.price_band` | 同一塔多个商店层的 price_band 随深度不下降 | CNT-037 / UT | 深层商店价格带更低 |

#### C-07　首领塔级奖励池与保底（3 条）

| 门禁 | 名称 | 阻断级别 | 关联 C 项 | 所需回填字段 | 判据 | 用例 | 反例 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| CS-B22 | 首领掉落非空 | 阻断 | C-07 | `floors[].reward_profile.boss_drop` | layer_type = boss 的层 boss_drop 非空且含掉落物 id 与数量 | CNT-038 / UT | boss_drop 为 null |
| CS-B23 | 保底合法 | 阻断 | C-07 | `floors[].reward_profile.pity_count` | 为 ≥ 1 的整数 | CNT-039 / UT | 写 0 |
| CS-B24 | 池标签有效 | 阻断 | C-07 | `tower.pool_tags` | 每个标签都在掉落池名册中存在 | CNT-040 / UT | 写一个不存在的标签 |

#### C-08　逐层命名与铭文（5 条）

| 门禁 | 名称 | 阻断级别 | 关联 C 项 | 所需回填字段 | 判据 | 用例 | 反例 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| CS-B25 | 层名唯一 | 阻断 | C-08 | `floors[].narrative.display_name` | 塔内所有非 null 层名互不相同 | CNT-041 / UT | 两层都叫 "霜厅" |
| CS-B26 | 层名长度 | 阻断 | C-08 | `floors[].narrative.display_name` | ≤ 8 字（字数口径见 length_rule） | CNT-042 / UT | 写 12 个字 |
| CS-B27 | 层名不含序号 | 阻断 | C-08 | `floors[].narrative.display_name` | 不匹配 第[一二三四五六七八九十\d]+[层阶层] / 下层 / 上层 | CNT-043 / UT | 叫 "第三层" |
| CS-B28 | 层名不剧透 | 告警 | C-08 | `floors[].narrative.display_name` | 不含 宝物 / 宝藏 / 宝箱 / 金库 / 商店 等词 | CNT-044 / UT | 叫 "宝物库" |
| CS-B29 | 铭文长度 | 告警 | C-08 | `floors[].narrative.epigraph` | 铭文非 null 时 ≤ 24 字（字数口径见 length_rule） | CNT-045 / UT | 写 40 字 |

#### C-09　装饰母题与禁忌（4 条）

| 门禁 | 名称 | 阻断级别 | 关联 C 项 | 所需回填字段 | 判据 | 用例 | 反例 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| CS-B30 | 禁忌非空 | 阻断 | C-09 | `tower.narrative.taboos` | 至少 1 条 | CNT-046 / UT | taboos 为空数组 |
| CS-B31 | 禁忌可检索 | 阻断 | C-09 | `tower.narrative.taboos` | 每条 ≥ 2 字，且不含 不 / 别 / 不要 / 禁止 等否定词（要写正向元素） | CNT-047 / UT | 写 "不要很丑" |
| CS-B32 | 母题非空 | 阻断 | C-09 | `floors[].narrative.motif` | 每层 motif 非空 | CNT-048 / UT | 某层 motif 为 null |
| CS-C02 | 禁忌未被违反 | 告警 | C-09 | `tower.narrative.taboos` | 产物中不出现 taboo 声明的元素（清单核对 + 人工抽检） | CNT-055 / RT | 生成结果出现 "活火" |

#### C-10　POI 与掉落物对应（5 条）

| 门禁 | 名称 | 阻断级别 | 关联 C 项 | 所需回填字段 | 判据 | 用例 | 反例 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| CS-B33 | POI 数量区间 | 阻断 | C-10 | `floors[].poi_profile.count` | count[0] ≤ count[1] 且 count[0] ≥ 0 | CNT-049 / UT | 写成 [6, 3] |
| CS-B34 | 强制 POI 可解析 | 阻断 | C-10 | `floors[].poi_profile.forced[].type`、`tower.poi_drop_map` | forced 中每个 type 都是 poi_drop_map 的键 | CNT-050 / UT | forced 写 "treasure" 但 map 里没有该键 |
| CS-B35 | POI 掉落非空 | 阻断 | C-10 | `tower.poi_drop_map` | 每个映射值含非空掉落物 id 与正数量 | CNT-051 / UT | 映射值为空对象 |
| CS-B36 | POI 区分度 | 告警 | C-10 | `tower.poi_drop_map` | 不同 POI 类型的掉落物不完全相同 | CNT-052 / UT | 所有 POI 都给 "gold" |
| CS-B37 | 断言可解析到掉落物 | 阻断 | C-10 | `floors[].assertions[]`、`tower.poi_drop_map` | 每条 poi_present 断言的 type 都能在 poi_drop_map 中找到 | CNT-053 / UT | 断言 shrine 但 map 无 shrine 键 |

### 2.3 阶段 C · 产物一致性（2 条）

CS-C01 与 CS-C02 已在上节按 C-04 / C-09 归组列出，此处按**执行阶段**重复列出，便于按阶段查阅；全表 55 条门禁，每个门禁码只定义一次。

| 门禁 | 名称 | 阻断级别 | 关联 C 项 | 所需回填字段 | 判据 | 用例 | 反例 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| CS-C01 | 实际精英比例 | 告警 | C-04 | `floors[].monster_profile.elite_ratio` | 产物中实际精英数 / 总怪数 与声明偏差 ≤ 15% | CNT-054 / RT | 注入 elite_ratio=0.2 但生成结果为 0 |
| CS-C02 | 禁忌未被违反 | 告警 | C-09 | `tower.narrative.taboos` | 产物中不出现 taboo 声明的元素（清单核对 + 人工抽检） | CNT-055 / RT | 生成结果出现 "活火" |

---

## 3. 反例构造要求

《测试规范》§1.2 规定：**每个门禁至少 1 条正例与 1 条反例**，门禁新增必须同时补。清单的「反例」列给出的是**最小破坏手法**，直接照做即可构造。

| 破坏手法 | 用于 | 注意 |
| --- | --- | --- |
| 置 null | 所有 B 类 | 置 null 的门禁应转 **SKIP** 而非 FAIL——这正是 SKIP 规则要验的东西 |
| 删键 | 路径级 SKIP | 键缺失与值为 null 都要触发 SKIP，但二者原因不同，报告里要能区分 |
| 越界 | 数值类（B05、B12、B26 等） | 取刚越界的值，不要取极端值 |
| 注入非法 id | A11、A12、A13、B08 | 用**语义上像真的但不存在的** id，比乱写更有效 |
| 单调性破坏 | B15、B18、B21 | 破坏**一层**即可，不要全错 |
| 交叉字段矛盾 | B09、B16、B17、B34、B37 | 让两个字段各自合法但互相矛盾 |

---

## 4. 用例登记

| 用例段 | 对应门禁 | 层级 | 数量 |
| --- | --- | --- | --- |
| CNT-001 ~ CNT-016 | CS-A01 ~ CS-A16 | UT / GT | 16 |
| CNT-017 ~ CNT-053 | CS-B01 ~ CS-B37 | UT / GT | 37 |
| CNT-054 ~ CNT-055 | CS-C01 ~ CS-C02 | RT | 2 |

**层级建议**：判据为纯值比较的用 UT；需要构造非法输入或注入矛盾字段的用 GT；需要跑生成器的用 RT。

**待同步动作**：
| # | 动作 | 落点 |
| --- | --- | --- |
| 1 | 模块前缀表新增 `CNT` | 《测试规范与用例规格》§2.1 |
| 2 | 登记 55 条用例 | 《测试规范与用例规格》§3 |
| 3 | 门禁列表补入内容门禁 | 《实现文档》§9 |
| 4 | 校验器实现后接入 P0/P1 | 《CI 流水线设计》§5 |

---

## 5. 回填进度度量

门禁面板不只显示“过了多少条”，还要显示**因为没填而跳过了多少条**——这是回填进度的客观指标。

| 指标 | 定义 | 目标 |
| --- | --- | --- |
| 已启用门禁数 | 其 `required_fields` 全部非 null 的门禁条数 | 随回填上升 |
| SKIP 数 | 因字段为 null 而跳过的门禁条数 | 随回填下降 |
| 阻断项通过率 | 阶段 A+B 中 `blocking` 且已启用的门禁，通过比例 | 100% |
| 告警项条数 | `warning` 门禁的告警条数 | 逐批清零 |

按 C 项拆分的 SKIP 数，就是**这份回填表当前的剩余工作量**。

---

## 6. 落地步骤

| # | 步骤 | 前置 | 产出 |
| --- | --- | --- | --- |
| 1 | 评审本清单，冻结判据 | 无 | 门禁清单 v1.0 批准 |
| 2 | 实现阶段 A 校验器（16 条） | 步骤 1 | 校验器 A |
| 3 | 接入 P0 提交期 | 步骤 2 | CI 配置更新 |
| 4 | 实现阶段 B 校验器（37 条，含 SKIP 规则） | 步骤 1 + 首轮回填数据 | 校验器 B |
| 5 | 补 55 条正例/反例用例 | 步骤 2/4 | 《测试规范》更新 |
| 6 | 实现阶段 C 校验器（2 条） | 步骤 4 | 校验器 C |
| 7 | 接入 P1 / P2 | 步骤 6 | CI 配置更新 |
| 8 | 面板显示回填进度 | 步骤 4 | 看板更新 |

**顺序建议**：先做阶段 A。它今天就能跑，且不依赖策划——这样即使回填拖到下个季度，文档体系的一致性仍然有人守。

---

## 7. 已确认口径（Q-01～Q-05）

本节五项口径已按建议值定案，直接作为判据来源。定案后若要变更，须按《文档体系总览》§5 的维护规则在同一 PR 内同步三处描述：门禁定义（`Samples/content_spec_gates.json`）、本文档 §2 门禁清单、《测试规范与用例规格》§3.11 用例断言。

| # | 口径问题 | 定案结论 | 判据来源 | 落地位置与未提供时的行为 |
| --- | --- | --- | --- | --- |
| Q-01 | 怪物 tier 名册由谁维护 | **全局名册**，由工具组维护，不随单个塔的内容规格走 | CS-B08～CS-B11 | `Samples/registry/global_registries.json` 的 `tier_registry`；未提供时 CS-B08～CS-B11 持续 SKIP，理由写明缺 Q-01 |
| Q-02 | 掉落池 id 名册在哪 | **全局名册**，与 tier 名册、奖励档位名册同处一地 | CS-B19、CS-B24、CS-B35 | 同一文件的 `pool_registry` 与 `reward_tier_registry`；未提供时相关门禁持续 SKIP，理由写明缺 Q-02 |
| Q-03 | 「玩法词」白名单范围 | **塔 / 关卡 / 地牢 / 副本** 四个起步，其余词需显式追加 | CS-B01 | 白名单落在校验器常量 `BAN_WORDS`；判定口径为「去掉类型词后仍须有实义词」，即纯类型词塔名非法 |
| Q-04 | 层名长度按汉字数还是字符数 | **按字数计**：汉字 1 字，ASCII 字母 0.5 字，其余字符不计 | CS-B26（连带 CS-B01 / CS-B02 / CS-B03 / CS-B29） | 口径写在门禁定义 `length_rule`，校验器实现为 `text_len()` |
| Q-05 | `CNT` 前缀是否批准 | **批准** `CNT` 前缀，内容规格门禁不再并入 `MAN` | 用例编号体系 | 《测试规范与用例规格》§3.11 的 CNT-001～CNT-055；编号规则见门禁定义 `case_id_rule` |

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：把 C-01~C-10 翻译为 55 条自动校验门禁（A 静态结构 16 / B 回填语义 37 / C 产物一致性 2）；每条给出判据、阻断级别、所需回填字段、用例编号与反例构造；定义 SKIP 语义与回填进度指标；给出 8 步落地顺序 | — |
| v1.1 | 2026-12-21 | 实跑校验器后修正：SKIP 规则细化为空容器 / 部分实例 / 外部依赖三类；CS-A15 改为支线层相对父层的口径；CS-B01 玩法词判定改为“须含实义词”；新增 `empty_is_skip` 与 `require_all_instances` 两个门禁属性 | — |
| v1.2 | 2026-12-21 | §7 原 Q-01～Q-05 五项口径按建议值定案并改写为「已确认口径」；新增 Q-03 判定口径（纯类型词非法）与 Q-04 字数口径（汉字 1 / ASCII 字母 0.5），同步 §2 中 CS-B01 / B02 / B03 / B26 / B29 五条判据文案；修正 §2.2 条数标注与 §2.3 重复列出的说明（原标注 37 条但实含 39 行） | — |