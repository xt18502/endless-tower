# 运行时与打包指南

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.1 |
| 日期 | 2026-12-21 |
| 状态 | 待实测（U1~U-6 已冻结，待 UE 机器执行探测脚本；见 §9） |
| 适用范围 | 塔层运行时生成（决策 B4）在编辑器与打包版中的部署、依赖、预算与降级 |
| 上游文档 | 《落码前置确认清单》v1.3 §1.3 / §7.4（依赖与降级路径）、《实现文档》v1.1 §10（性能预算）、《环境搭建指南》v1.0（编辑器侧安装） |
| 关联工具 | `tools/verify_ue_python_env.py` |

---

## 0. 文档定位与阅读顺序

本文档回答：**塔层在玩家手上生成时，Python 从哪来、依赖从哪来、跑不动怎么办、打包版怎么验。**

三条边界：

1. **不重复《环境搭建指南》**。编辑器内的开发环境安装见那份；本文只写**运行时与打包**的约束。
2. **不重复《实现文档》§10**。预算数字的来源是那里，本文写的是**预算如何约束行为**。
3. **待实测项不猜**。凡是依赖目标 UE 版本实际行为的，一律标注「待实测」并给出验证方法，不写未经验证的断言。

阅读顺序：先看 §2（打包构建启用 Python）确认机制，再看 §3（依赖随包），最后按需查 §5（降级）与 §8（排查）。

---

## 1. 三种运行形态

同一份 `core` 代码跑在三个宿主上，约束不同：

| 形态 | 解释器 | 依赖来源 | 用途 | 时延敏感度 |
| --- | --- | --- | --- | --- |
| **离线 CLI** | 宿主 Python（3.9+） | 宿主环境或 pip | 批量出层、出图、出报告、CI | 低 |
| **编辑器内** | UE 内置 Python | vendored + Additional Paths | 关卡编辑、Commandlet、预览 | 中 |
| **打包版** | UE 内置 Python（Interpreter 模式） | vendored + Additional Paths | **玩家游玩时生成塔层**（决策 B4） | **高** |

**关键约束**：打包版是唯一有硬时延要求的形态。玩家按下「进入下一层」后必须在一秒量级内看到可玩的层，否则体验崩塌。

---

## 2. 打包构建启用 Python

### 2.1 机制

| 项 | 设置 | 位置 | 状态 |
| --- | --- | --- | --- |
| 插件 | `PythonScriptPlugin` | 项目 Plugins 目录 | 需启用 |
| Python 初始化模式 | **Interpreter** | Project Settings > Plugins > Python > Python Init Mode | **待实测**：默认的 Evaluator 模式不会把解释器嵌进产物 |
| 附加路径 | vendored 目录 | Project Settings > Plugins > Python > Additional Paths | 见 §3 |
| 隔离模式 | 默认开启 | 同上 | 系统 site-packages 不可见，是好事 |

> **MUST**：打包版必须切到 **Interpreter** 模式并实测确认解释器已随包启动，否则运行时生成在打包版上直接不可用，而编辑器上一切正常——这是最容易漏测的失败模式。

### 2.2 脚本如何进包

| 内容 | 位置 | 是否进包 |
| --- | --- | --- |
| `mapgen` 包源码 | `Plugins/MapGenDiffusion/Content/Python/` | **是**（Python 插件按 Content 目录规则收集） |
| vendored 依赖 | `Plugins/MapGenDiffusion/Content/Python/Libs/` | **是**（同上，但需实测确认二进制 DLL 未被剥离） |
| 主题 spec | `Content/Themes/` | 是（普通 Content） |
| 母材质与贴图 | `Content/Textures/`、`Content/Materials/` | 是 |

**MUST**：vendored 目录必须落在 `Content/` 下，否则打包构建不会收录。

### 2.3 打包版不可用的能力

| 能力 | 编辑器 | 打包版 | 运行时如何规避 |
| --- | --- | --- | --- |
| `unreal` 模块的编辑器类（EditorAssetLibrary 等） | 可用 | **不可用** | 运行时只用 `unreal` 的运行时类与 `ue_bridge.scene` |
| Commandlet | 可用 | 不可用 | 批量作业一律在编辑器内跑 |
| 资产写入 | 可用 | 需 RuntimeHash / 预置资产 | 运行时只读预置资产 + 动态 Spawn |

**MUST**：`ue_bridge` 必须拆成 `ue_bridge.editor`（仅编辑器）与 `ue_bridge.runtime`（两端可用）。运行时路径**不得 import 任何编辑器专用模块**，否则打包版会在 import 期崩溃——而且崩溃点往往在玩家点下按钮之后。

---

## 3. 依赖随包

### 3.1 供给形态（已拍板）

决策 D-02 的**路径 a**，供给形态为**项目内 vendored 目录**：

~~~
Plugins/MapGenDiffusion/Content/Python/Libs/
├── numpy/           # 1.26.4
├── numpy.libs/
├── scipy/           # 1.11.4
├── scipy.libs/
├── shapely/         # 2.0.6
├── shapely.libs/
└── VENDOR_MANIFEST.json
~~~

挂载方式：Project Settings > Plugins > Python > **Additional Paths** 指向 `Plugins/MapGenDiffusion/Content/Python/Libs`。

### 3.2 目标解释器与 wheel tag

| UE 版本 | 捆绑 Python | wheel tag |
| --- | --- | --- |
| 5.0 ~ 5.2 | 3.9 | cp39 |
| 5.3 ~ 5.6 | 3.11 | cp311 |
| 5.7+ | 3.12 | cp312 |

三个 tag 的 win_amd64 wheel 均已确认存在（numpy 1.26.4 / scipy 1.11.4 / shapely 2.0.6）。

**MUST**：vendored 目录按**项目实际 UE 版本**安装对应 tag。同一仓库要支持多个 UE 版本时，按 tag 分子目录并在 Additional Paths 里按版本选择，或直接锁定单一 UE 版本。

### 3.3 冲突处理（U4）

| 情况 | 症状 | 处理 |
| --- | --- | --- |
| 官方 Python Foundation Packages 插件已启用 | 引擎 site-packages 里有一份 numpy，vendored 里又有一份 | **关闭官方插件**，或确认加载顺序后确保只有一份被 import |
| 探测脚本报 numpy 的 `path` 不在 vendored 目录 | 加载了引擎侧那份 | 同上；报告 `path` 是判定依据 |

**MUST NOT**：把包装进引擎的 `site-packages`。引擎升级会覆盖它，且每台机器状态不同，团队不一致。

### 3.4 版本与兼容约束

| 包 | 固定版本 | 约束 |
| --- | --- | --- |
| numpy | 1.26.4 | 基座 |
| scipy | 1.11.4 | 要求 numpy `>=1.21.6,<1.28.0` ✓ |
| shapely | 2.0.6 | 要求 numpy `>=1.14,<3`；GEOS 内联于 wheel，无需外部 DLL ✓ |

### 3.5 供应链卫生

| 项 | 要求 |
| --- | --- |
| 清单 | `VENDOR_MANIFEST.json` 记录每个包的名称、版本、wheel 文件名、sha256 |
| 审计 | 每次升级 vendor 都要更新清单并复核 sha256 |
| 离线安装 | 从本地 wheel 解压进目录，**不在编辑器启动时联网 pip 安装** |
| 目录治理 | vendored 目录纳入版本控制，但必须有明确的升级流程，避免"谁改谁负责"的野区 |

---

## 4. 运行时预算模型

### 4.1 时间预算

| 路径 | 预算 | 来源 |
| --- | --- | --- |
| 单层几何生成 | < 200 ms | 实现文档 §10 |
| 单层测地距离场 | < 50 ms | 同上 |
| 单层覆盖布点 | < 100 ms | 同上 |
| 单层全流程（含门禁） | < 500 ms | 同上 |
| **单层运行时生成** | **< 1000 ms** | `max_generate_ms` 默认 1000 |

**约束机制**：`RuntimeConfig.max_generate_ms`（默认 1000）。超时抛 `RuntimeBudgetError`。

**MUST**：计时从「生成函数入口」到「结果可装配」为止，**不含** UE 侧的场景装配（Spawn Actor、网格生成、导航构建）。把装配时间算进来会让预算失去意义——那是引擎的工作，不是生成器的。

### 4.2 内存预算

| 项 | 预算 | 说明 |
| --- | --- | --- |
| 峰值工作集 | < 64 MB | 单层 800×600 网格 + 中间结构 |
| 常驻缓存 | < 16 MB | 主题 spec、语素库、符号映射表 |

**MUST**：生成过程中不缓存整层结果到全局。单层数据用完即释放。跨层共享的只有**只读**资产（主题、语素库）。

### 4.3 降级顺序

超出预算时按固定顺序降级，**不得跳序**：

~~~
1. 降低洞腔场网格分辨率        （0.20 m → 0.25 m → 0.30 m）
2. 减少覆盖验证的补点上限
3. 放宽修补轮数                （默认 8 轮 → 4 轮）
4. 运行时改读离线缓存          （路径 c，见 §5.3）
~~~

**MUST**：降级过程必须**记录到日志与 manifest**，否则线上出现的"这层比那层粗糙"无法归因。

### 4.4 门禁预算

| 项 | 默认 | 说明 |
| --- | --- | --- |
| `run_gates` | True | 运行时是否跑门禁 |
| `gate_subset` | `["connectivity", "coverage"]` | 只跑这两项（D-06：至少连通性与覆盖） |
| 预算占比 | 门禁总耗时的上限为总预算的 30% | 门禁超支时按 §4.3 顺序降级 |

**MUST**：**连通性门禁不可关闭**。关掉它意味着可能生成玩家走不通的层。

---

## 5. 崩溃安全

### 5.1 失败分类

| 类别 | 例 | 处理 |
| --- | --- | --- |
| **可重试** | 门禁未过、几何拓扑错误、预算超时 | 换种子重生成，上限 `retry_limit`（默认 3） |
| **不可重试** | 配置非法、主题 spec 冲突、依赖缺失 | 立即抛 `ConfigError` / `ThemeError`，不重试 |
| **致命** | 解释器崩溃、原生库加载失败 | 进程级失败，必须在启动自检阶段拦住 |

### 5.2 重试策略

~~~
for attempt in range(retry_limit):
    seed = derive_seed(base_seed, attempt)
    try:
        result = generate(seed)
        issues = run_gates(result, gate_subset)
        if not blocking(issues):
            return result
    except (GeometryError, ValidationError, RuntimeBudgetError):
        continue
raise ValidationError(issues)
~~~

**MUST**：换种子重试**必须重新派生种子**，不得用同一种子重复跑（同样的输入必然得到同样的失败）。重试必须走完整的生成流程，不得只重跑失败的那一步。

### 5.3 降级路径 c（应急）

| 项 | 说明 |
| --- | --- |
| 触发条件 | **仅当 U2 判定打包构建中 Additional Paths 不生效时启用** |
| 形态 | 运行时读离线烘焙的层缓存（几何已烘好，运行时只装配） |
| 影响 | **重议 D-01**：运行时不再"生成"，改为"装配"，B4 的实时生成体验被牺牲 |
| 前置 | 需重议 D-01 与 B4 的取舍，并重写《实现文档》阶段 5 |

**MUST**：路径 c 启用前必须走一次决策重议，不得由实现层自行切换。

### 5.4 启动自检

打包版首次运行时执行一次自检，把失败挡在玩家点下按钮之前：

| 检查 | 失败处理 |
| --- | --- |
| 解释器可用 | 致命，弹窗提示并禁用塔层入口 |
| numpy 可导入且版本匹配 | 致命，同上 |
| scipy 可导入 | 降级（自研栅格算子），记录告警 |
| shapely 可导入 | 降级（Clipper2 后端），记录告警 |
| 主题 spec 可读 | 致命 |

**MUST**：自检结果在一次会话内缓存，不要每次进塔层都重跑。

---

## 6. 打包流程 Checklist

| # | 步骤 | 通过判据 |
| --- | --- | --- |
| 1 | 启用 `PythonScriptPlugin` | 项目设置中可见 |
| 2 | Python Init Mode = Interpreter | 设置项已保存 |
| 3 | Additional Paths 指向 vendored 目录 | 路径指向 `Plugins/MapGenDiffusion/Content/Python/Libs` |
| 4 | vendored 目录已安装且 tag 匹配 UE 版本 | `VENDOR_MANIFEST.json` 与实际目录一致 |
| 5 | 官方 Python Foundation Packages 插件状态明确 | 已关闭，或已记录冲突处理方式 |
| 6 | 打包 Development Shipping | 构建成功 |
| 7 | 打包版内执行 `tools/verify_ue_python_env.py` | 输出完整，`native_ok = true` |
| 8 | 打包版内生成一层并计时 | < `max_generate_ms` |
| 9 | 打包版内门禁通过 | 无 blocking issue |
| 10 | 打包版内依赖来源确认 | numpy 的 `path` 指向 vendored 目录 |

**MUST**：第 7 步在**打包版**里做，不是在编辑器里做。编辑器与打包版的 Python 初始化路径不同，编辑器通过不代表打包版通过。

---

## 7. 双形态验证规程

### 7.1 探测脚本的两种跑法

| 场景 | 命令 |
| --- | --- |
| 编辑器内 | 在 Python 控制台执行 `exec(open(r"<绝对路径>/tools/verify_ue_python_env.py").read())` |
| 命令行 | `"<Engine>/Binaries/ThirdParty/Python3/Win64/python.exe" "<路径>/tools/verify_ue_python_env.py"` |
| 打包版内 | 同"编辑器内"，但需先把脚本拷进包内可达位置 |

### 7.2 判定表

| 场景 | 必须满足 | 记录到 |
| --- | --- | --- |
| 编辑器内 | `python.version` 与目标版本矩阵一致；三包 `import_ok = true`；`native_ok = true` | 《落码前置确认清单》§1.3.5 |
| 打包版内 | 同上，且 `numpy.path` 指向 vendored 目录 | 同上 + 本文档 §9 状态表 |
| 双形态一致性 | 同一层种子在两个宿主下产出的几何**逐字节一致** | 《测试规范》双宿主一致性规程 |

### 7.3 失败处置

| 失败 | 处置 |
| --- | --- |
| 编辑器通过、打包版失败 | 优先查 Interpreter 模式与 Additional Paths 是否随包生效（即 U2） |
| shapely `native_ok = false` | GEOS 未加载（U3）→ 切 Clipper2 后端 |
| numpy 重复安装（U4） | 关官方插件，确认 `path` |
| 打包版 Python 未初始化 | Init Mode 未切或插件未启用 |

---

## 8. 故障排查

| 症状 | 可能原因 | 排查 |
| --- | --- | --- |
| 打包版里 `import mapgen` 失败 | 脚本未进包 | 检查 `Content/Python/` 位置与打包日志 |
| `ModuleNotFoundError: numpy` | Additional Paths 未生效 / vendored 缺失 | 跑探测脚本看 `numpy.path` |
| `ImportError: DLL load failed`（shapely） | GEOS 依赖缺失 | U3；切 Clipper2 |
| `RuntimeBudgetError` 频繁 | 层面积超预算 / 网格分辨率过高 | 查 §4.3 降级是否生效；核对 A8 规模预算 |
| 门禁总不过 | 几何质量不足或参数不适配 | 看 issues 明细；不要直接放宽门禁 |
| 编辑器与打包版结果不一致 | 依赖版本不同或种子派生不一致 | 对比两边 `numpy.version` 与种子 |
| 首层加载卡顿 | import 期做了重初始化 | 违反实现文档 §2.1 的 MUST；检查模块顶层代码 |
| 生成成功但场景没出来 | `ue_bridge.scene` 装配失败 | 查日志；确认运行时未 import 编辑器模块 |

---

## 9. 待实测项状态（已冻结：待 UE 机器实测）

本节六项已于 2026-12-21 **冻结**：本轮不填估算结论，文档其余部分保持可评审、可实施。冻结期间的行为约定：

- 降级路径 a（vendored 依赖随包分发）按**成立**推进，但统一标注为「未实测」，不得据此关闭《风险登记册与版本管理规范》中的 RSK-001～RSK-004
- 「Interpreter 模式是否随包启动」未实测前，打包版运行时生成按**不可用**兜底设计，不做乐观假设
- 数据到位后按「跑探测脚本 → 回填本表 → 同步《落码前置确认清单》§1.3.5」三步关闭，文档结构不需要重写

执行 `tools/verify_ue_python_env.py` 后回填本表，并把结论同步到《落码前置确认清单》§1.3.5。

| # | 待确认项 | 判定依据 | 状态 | 结论 | 影响 |
| --- | --- | --- | --- | --- | --- |
| U1 | 目标 UE 版本 → 捆绑 Python 版本 → wheel tag | `python.version` | 待实测（已冻结） | — | 决定依赖 wheel tag 是否可用 |
| U2 | 打包构建中 Additional Paths 是否生效 | 打包版探测脚本的 `numpy.path` | 待实测（已冻结） | 决定路径 a 是否成立、是否触发路径 c | 路径 a 的成立前提 |
| U3 | shapely 的 GEOS 原生依赖能否加载 | `native_ok` | 待实测（已冻结） | 为 false 则切 Clipper2 后端 | 布尔运算后端选型 |
| U4 | 官方插件与 vendored numpy 是否重复 | 探测脚本报告的 `numpy.path` | 待实测（已冻结） | 决定是否关闭官方插件 | 依赖供给方式 |
| U5 | Python Init Mode = Interpreter 时解释器是否随包启动 | 打包版能否 `import unreal` 并执行 | 待实测（已冻结） | — | 打包版运行时生成是否成立 |
| U6 | `Content/Python/Libs` 下的原生 DLL 是否被打包流程收录 | 打包产物中是否存在 `shapely.libs` | 待实测（已冻结） | — | 决定 vendored 目录位置是否需调整 |

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：三种运行形态、打包构建启用 Python 的机制与不可用能力、依赖随包与冲突处理、运行时预算模型与降级顺序、崩溃安全与降级路径 c、10 步打包 Checklist、双形态验证规程、故障排查表；新增 U5 / U6 两个待实测项 | — |
| v1.1 | 2026-12-21 | §9 待实测项合并为单表（U1～U6 六项，补齐原先拆成两表的格式缺陷），并统一标注「已冻结：待 UE 机器实测」；冻结期间降级路径 a 按成立推进但标未实测，打包版运行时生成按不可用兜底 | — |
