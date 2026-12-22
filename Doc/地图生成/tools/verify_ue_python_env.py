"""UE 内置 Python 依赖环境探测脚本（诊断工具，非模块实现）。

目的
    在装有 UE5 的机器上，一次性确定 numpy / scipy / shapely 在 UE 内置 Python
    中是否可用、来自哪个路径、其原生扩展能否加载，以及当前进程是编辑器还是打包构建。
    输出人读摘要 + 同目录 JSON 报告，供《落码前置确认清单》§2.3 的 U1~U4 结论落档。

用法
    1) UE 编辑器内（输出日志的 Python 控制台）：
         exec(open(r"<本文件绝对路径>").read())
    2) UE 自带解释器（命令行）：
         "<Engine>/Binaries/ThirdParty/Python3/Win64/python.exe" "<本文件绝对路径>"
    3) 打包后的游戏：需项目已启用运行时 Python，在游戏内触发一次执行。

注意
    本脚本只读不改，不安装任何包，不写引擎目录。
"""

import datetime
import importlib
import json
import os
import platform
import site
import sys
import sysconfig

TARGETS = ("numpy", "scipy", "shapely")
OPTIONAL = ("PIL", "yaml", "requests")


def _native_check(mod):
    """执行一次会真正加载原生扩展的操作，返回 (ok, detail)。"""
    name = mod.__name__
    try:
        if name == "numpy":
            import numpy as np
            a = np.arange(9, dtype=np.float64).reshape(3, 3)
            val = float(np.linalg.norm(a @ a.T))
            return True, "linalg.norm=%.6f" % val
        if name == "scipy":
            import numpy as np
            from scipy import ndimage
            d = ndimage.distance_transform_edt(np.ones((8, 8)))
            return True, "distance_transform_edt.max=%.3f" % float(d.max())
        if name == "shapely":
            from shapely.geometry import Polygon
            p = Polygon([(0, 0), (4, 0), (4, 4), (0, 4)])
            area = float(p.area)
            buffered = float(p.buffer(0.25).area)
            return True, "area=%.3f buffered=%.3f" % (area, buffered)
    except Exception as exc:
        return False, "%s: %s" % (type(exc).__name__, exc)
    return None, "no native check defined"


def probe(mod_name):
    rec = {
        "name": mod_name,
        "importable": False,
        "version": None,
        "path": None,
        "native_ok": None,
        "native_detail": None,
        "error": None,
    }
    try:
        mod = importlib.import_module(mod_name)
    except Exception as exc:
        rec["error"] = "%s: %s" % (type(exc).__name__, exc)
        return rec
    rec["importable"] = True
    rec["version"] = getattr(mod, "__version__", None)
    rec["path"] = getattr(mod, "__file__", None)
    ok, detail = _native_check(mod)
    rec["native_ok"] = ok
    rec["native_detail"] = detail
    return rec


def detect_ue():
    info = {"unreal_importable": False, "is_editor": None, "engine_version": None}
    try:
        import unreal
        info["unreal_importable"] = True
    except Exception:
        return info
    try:
        info["is_editor"] = bool(unreal.IsEditor())
    except Exception:
        pass
    try:
        info["engine_version"] = unreal.SystemLibrary.get_engine_version()
    except Exception:
        pass
    return info


def main():
    report = {
        "timestamp": datetime.datetime.now().isoformat(timespec="seconds"),
        "python": {
            "version": platform.python_version(),
            "implementation": platform.python_implementation(),
            "executable": sys.executable,
            "prefix": sys.prefix,
            "base_prefix": getattr(sys, "base_prefix", None),
            "platform": platform.platform(),
            "machine": platform.machine(),
        },
        "ue": detect_ue(),
        "site": {
            "purelib": sysconfig.get_paths().get("purelib"),
            "sitepackages": site.getsitepackages() if hasattr(site, "getsitepackages") else None,
            "usersite": site.getusersitepackages() if hasattr(site, "getusersitepackages") else None,
            "isolated": os.environ.get("UE_PYTHONPATH") is None,
        },
        "sys_path": list(sys.path),
        "targets": [probe(m) for m in TARGETS],
        "optional": [probe(m) for m in OPTIONAL],
    }

    print("=" * 68)
    print("UE Python 环境探测")
    print("=" * 68)
    print("Python      : %s (%s)" % (report["python"]["version"], report["python"]["implementation"]))
    print("解释器      : %s" % report["python"]["executable"])
    print("UE 可用     : %s   编辑器=%s   引擎=%s" % (
        report["ue"]["unreal_importable"], report["ue"]["is_editor"], report["ue"]["engine_version"]))
    print("-" * 68)
    for rec in report["targets"] + report["optional"]:
        if rec["importable"]:
            print("[OK]   %-9s %-10s native=%-5s %s" % (
                rec["name"], rec["version"], rec["native_ok"], rec["path"]))
            if rec["native_detail"]:
                print("       %s" % rec["native_detail"])
        else:
            print("[MISS] %-9s %s" % (rec["name"], rec["error"]))
    print("-" * 68)

    out_dir = os.path.dirname(os.path.abspath(__file__))
    out_path = os.path.join(out_dir, "ue_python_env_report.json")
    with open(out_path, "w", encoding="utf-8") as handle:
        json.dump(report, handle, indent=2, ensure_ascii=False)
    print("报告已写入: %s" % out_path)
    return report


if __name__ == "__main__":
    main()
