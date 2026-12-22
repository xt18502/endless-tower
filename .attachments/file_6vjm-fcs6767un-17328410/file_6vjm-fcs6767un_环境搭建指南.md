
---

# 环境搭建指南

| 项 | 内容 |
| --- | --- |
| 文档版本 | v1.0 |
| 日期 | 2026-12-21 |
| 状态 | 已评审 |
| 适用对象 | 第一次接触本项目的工程师 / 美术 |
| 目标 | 在 30 分钟内把本地环境装到「能跑探测脚本、能跑离线工具、能进 UE 编辑器」的状态 |
| 前置文档 | 《落码前置确认清单》v1.3 §1.3（依赖核实结论） |

---

## 0. 前置条件

| 项 | 要求 | 说明 |
| --- | --- | --- |
| UE 版本 | 5.3 及以上 | 5.0~5.2 捆绑 Python 3.9，5.3~5.6 为 3.11，5.7+ 为 3.12 |
| 宿主 Python | 3.9 ~ 3.13 | 仅用于离线 CLI；不要求与 UE 相同版本 |
| 磁盘 | 15 GB | UE 引擎本身约 60 GB，另需 vendored 依赖约 120 MB |
| GPU | 阶段 0~3 不需要 | 阶段 4 起的扩散环节需要 ≥ 12 GB 显存的 NVIDIA 卡 |

**先确认版本**：在 UE 编辑器的输出日志里执行
```
import sys; print(sys.version)
```
或直接运行《环境搭建指南》§2 的探测脚本。

---

## 1. 目录约定

| 路径 | 内容 | 是否纳入版本控制 |
| --- | --- | --- |
| `Plugins/MapGenDiffusion/` | 插件源码与 vendored 依赖 | **是** |
| `Plugins/MapGenDiffusion/Content/Python/` | Python 模块与第三方库 | **是** |
| `Plugins/MapGenDiffusion/Content/Python/mapgen/` | core 与 ue_bridge 包 | **是** |
| `Plugins/MapGenDiffusion/Content/Python/Libs/` | vendored 第三方库 | **是** |
| `Plugins/MapGenDiffusion/Content/Python/Libs/VENDOR_MANIFEST.json` | 依赖来源与校验和 | **是** |
| `Content/MapGen/` | 生成的资产（母材质、区域资产、贴图） | 母材质与固定资产是；生成产物按项目策略 |
| `Saved/MapGen/` | 离线工具的中间产物 | 否（加入 .gitignore） |

---

## 2. 第一步：探测 UE 的 Python 环境

先跑探测脚本，确认基线，再决定用哪个 wheel tag。

**编辑器内**：输出日志切到 Python 控制台，执行

```
exec(open(r"<绝对路径>/D:/UE5/设计文档/tools/verify_ue_python_env.py").read())
```

**命令行**（推荐，便于留档）：

```
"<Engine>/Binaries/ThirdParty/Python3/Win64/python.exe" "D:/UE5/设计文档/tools/verify_ue_python_env.py"
```

输出：控制台摘要 + 同目录 `ue_python_env_report.json`。

**必须记录的三项**：

| 读数 | 用途 |
| --- | --- |
| `python.version` | 决定 wheel tag：3.9→cp39，3.11→cp311，3.12→cp312 |
| `targets[].path` | 看 numpy/scipy 是否已存在、来自哪里（引擎 site-packages 还是别处） |
| `targets[].native_ok` | 看原生扩展能否加载；shapely 若为 false 需单独处理 |

---

## 3. 第二步：安装 vendored 依赖

### 3.1 下载 wheel

用**宿主 Python** 的 pip 下载，但指定目标解释器的 tag。三者都支持：

```
# 把 <TAG> 换成 cp39 / cp311 / cp312
python -m pip download --only-binary=:all: --no-deps ^
  --python-version <TAG_major><TAG_minor> --implementation cp --abi <TAG> ^
  --platform win_amd64 -d ./wheels ^
  numpy==1.26.4 scipy==1.11.4 shapely==2.0.6
```

> `--no-deps` 用于避免 pip 顺带拉 numpy 2.x；numpy 由上面显式指定版本，一并下载。

### 3.2 解压进 vendored 目录

whl 本质是 zip，需先改扩展名：

```
$libs = "Plugins/MapGenDiffusion/Content/Python/Libs"
New-Item -ItemType Directory -Force -Path $libs | Out-Null
Get-ChildItem ./wheels/*.whl | ForEach-Object {
    $zip = Join-Path $_.DirectoryName ($_.BaseName + ".zip")
    Copy-Item $_.FullName $zip -Force
    Expand-Archive -Path $zip -DestinationPath $libs -Force
    Remove-Item $zip -Force
}
```

解压后应得到（目录名保持 wheel 内的原样）：

```
Libs/
├── numpy/        numpy.libs/        # 1.26.4
├── scipy/        scipy.libs/        # 1.11.4
├── shapely/      shapely.libs/      # 2.0.6
└── VENDOR_MANIFEST.json
```

### 3.3 写 VENDOR_MANIFEST.json

```json
{
  "generated_at": "2026-12-21",
  "target_tag": "cp311",
  "packages": [
    { "name": "numpy",   "version": "1.26.4", "wheel": "numpy-1.26.4-cp311-cp311-win_amd64.whl",  "sha256": "…" },
    { "name": "scipy",   "version": "1.11.4", "wheel": "scipy-1.11.4-cp311-cp311-win_amd64.whl",  "sha256": "…" },
    { "name": "shapely", "version": "2.0.6",  "wheel": "shapely-2.0.6-cp311-cp311-win_amd64.whl",  "sha256": "…" }
  ]
}
```

sha256 用 `Get-FileHash ./wheels/<wheel> -Algorithm SHA256` 取。

---

## 4. 第三步：挂载路径

### 4.1 首选：放进插件的 Content/Python

UE 会**自动**把 `<插件>/Content/Python` 加入 `sys.path`，编辑器与打包构建都生效，无需任何项目设置。

```
Plugins/MapGenDiffusion/Content/Python/
├── mapgen/          # 我们的包
├── numpy/  numpy.libs/
├── scipy/  scipy.libs/
├── shapely/ shapely.libs/
└── VENDOR_MANIFEST.json
```

代价：第三方包与自有模块平铺在同一层，命名冲突风险。缓解：`mapgen` 是唯一自有顶层包名，且禁止引入其他同名顶层包。

### 4.2 备选：独立 Libs 目录 + Additional Paths

若不希望第三方包与自有模块混放：

1. 把 Libs 放 `Plugins/MapGenDiffusion/Content/Python/Libs/`
2. 编辑 **Project Settings > Plugins > Python > Additional Paths**，加入该目录的**相对项目根路径**

**必须在打包版中验证 Additional Paths 是否生效**（U2 / U3b）。若不生效，改用 4.1。

### 4.3 打包保底：RuntimeDependencies

无论用哪种方式，都建议在 `MapGenDiffusion.uplugin` 中显式声明运行时依赖，避免打包时漏文件：

```json
{
  "Name": "MapGenDiffusion",
  "Modules": [ { "Name": "MapGenDiffusionCore", "Type": "Runtime", "LoadingPhase": "Default" } ],
  "Plugins": [ { "Name": "PythonScriptPlugin", "Enabled": true } ],
  "RuntimeDependencies": [
    { "RelativePath": "Content/Python/Libs/numpy", "Type": "Directory" },
    { "RelativePath": "Content/Python/Libs/numpy.libs", "Type": "Directory" },
    { "RelativePath": "Content/Python/Libs/scipy", "Type": "Directory" },
    { "RelativePath": "Content/Python/Libs/scipy.libs", "Type": "Directory" },
    { "RelativePath": "Content/Python/Libs/shapely", "Type": "Directory" },
    { "RelativePath": "Content/Python/Libs/shapely.libs", "Type": "Directory" }
  ]
}
```

---

## 5. 第四步：插件启用清单

| 插件 | 必开 | 用途 |
| --- | --- | --- |
| Python Editor Script Plugin | **是** | Python 脚本支持 |
| Editor Scripting Utilities | **是** | 导入与批量操作 |
| MapGenDiffusion（自研） | **是** | 本模块 |
| Python Foundation Packages | 可选 | 仅本地开发便利；**不可作为依赖来源**（装到 Intermediate，打包不进产物） |

如果开启了 Python Foundation Packages，注意它可能已装一份 numpy 到 `Intermediate/PipInstall/`，与 vendored 目录形成重复安装。探测脚本的 `targets[].path` 能看出来；需要时关闭该插件。

---

## 6. 第五步：离线工具链

离线 CLI 用宿主 Python，与 UE 的 Python 互不影响。

```
cd <项目根>/Tools
python -m venv .venv
.\.venv\Scripts\activate
pip install -e ../Plugins/MapGenDiffusion/Content/Python
```

开发期用 `-e`（可编辑安装），改动即时生效。

---

## 7. 第六步：验证

### 7.1 编辑器内

| 检查 | 期望 |
| --- | --- |
| `import numpy; numpy.__version__` | 1.26.4 |
| `import scipy; scipy.__version__` | 1.11.4 |
| `import shapely; shapely.__version__` | 2.0.6 |
| `from shapely.geometry import Polygon; Polygon([(0,0),(4,0),(4,4)]).area` | 8.0（能算面积说明 GEOS 原生库已加载） |
| `import mapgen` | 无异常 |
| 跑探测脚本 | 三包 `native_ok = true` |

### 7.2 打包构建内

必须单独验证，这是 U2 / U3b 的落档依据：

1. 打包一个 Development 构建（Shipping 先不急）
2. 在游戏内触发一次 Python 执行
3. 重复 7.1 的检查项

若打包版里 `import numpy` 失败 → 触发降级路径 c（运行时读离线缓存，弱化 D-01），并重议决策。

---

## 8. 常见故障

| 症状 | 原因 | 处理 |
| --- | --- | --- |
| `ModuleNotFoundError: numpy` | 隔离解释器看不到系统 site-packages | 确认 vendored 目录已挂载；不要靠系统 pip |
| 系统 pip 装了包但 UE 里没有 | UE 用隔离解释器 | 只能装到 vendored 目录 |
| UE 里装出两份 numpy 导致 ABI 报错 | 官方插件的 Intermediate 安装与 vendored 冲突 | 关闭官方插件，或只保留一份 |
| `ImportError: DLL load failed`（numpy/scipy/shapely） | 原生库依赖的 VC++ 运行库缺失或版本不符 | 确认机器已装 Visual C++ Redistributable；或改用对应 wheel |
| shapely 导入成功但 `.area` 报错 | GEOS 原生库未加载 | 确认 `shapely.libs` 目录完整且被随包带走 |
| 打包版里完全找不到 Python | Shipping 默认不含 Python | 项目设置中启用；并在 `.uplugin` 声明 RuntimeDependencies |
| 引擎升级后依赖失效 | 引擎目录被覆盖 | 依赖在项目内 vendored 即不受影响；这也是选 vendored 的原因 |
| UE_PYTHONPATH 设了但没生效 | 隔离模式优先 | 改用 Additional Paths |

---

## 9. 卸载与重装依赖

重装（升级版本）时：

1. 更新 `VENDOR_MANIFEST.json`
2. 删除 Libs 下对应包目录（**只删该包**，不要整目录清空）
3. 重新下载并解压新版本
4. 重跑 §7.1 的验证

**不要**在 UE 正在运行时改 Libs 目录。

---

## 修订记录

| 版本 | 日期 | 修订 | 作者 |
| --- | --- | --- | --- |
| v1.0 | 2026-12-21 | 初稿：依赖安装、路径挂载、插件启用、离线工具链、编辑器与打包版双验证、故障排查 | — |
