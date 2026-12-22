#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""内容规格（ContentSpec）自动校验器。

依据《C-01～C-10 自动校验门禁清单》与 Samples/content_spec_gates.json，
校验回填后的内容规格文件。门禁定义、判据、阻断级别、所需回填字段全部来自 JSON，
本文件只实现判定逻辑——两者不重复。

用法:
    python tools/validate_content_spec.py <spec.json>
        [--gates <gates.json>] [--theme <theme.json>] [--registries <reg.json>]
        [--report <out.json>] [--quiet]

退出码（沿用《CI 流水线设计》§5.3，不新增）:
    0  全部通过（可能存在 SKIP）
    1  参数错误 / 文件不可解析
    2  门禁阻断（存在 blocking 级 issue）
"""
import argparse, io, json, os, re, sys

POI_TYPES = {"city","village","tower_major","tower_minor","shrine","ruins","cave","mine","port","ford","landmark"}
LAYER_TYPES = {"normal","branch","shop","mechanism","boss","teleport"}
LAYER_ROLES = {"entry","transition","dense","pressure","reward","service","mechanism","secret","boss"}
ASSERTION_KINDS = {"poi_present","poi_count_range","monster_count_range","monster_pool_contains",
 "monster_pool_excludes","area_range","corridor_width_min","loop_count_range","reward_budget_range",
 "light_intensity_max","fog_density_min","contains_morpheme","excludes_morpheme","boss_present"}
BAN_WORDS = ("塔","关卡","地牢","副本")
SPOIL_WORDS = ("宝物","宝藏","宝箱","金库","商店")
SEQ_RE = re.compile(r"(第[一二三四五六七八九十\d]+[层阶层])|(下层)|(上层)")
NEG_RE = re.compile(r"(不要|别|禁止|不得|不该)")

def load(path):
    # utf-8-sig：带 BOM 的文件仍可解析，BOM 本身交给 CS-A01 判定，避免在入口处直接退出
    with io.open(path, encoding="utf-8-sig") as f:
        return json.load(f)

def dig(doc, jp):
    parts = [p for p in jp.replace("$.","").split(".") if p]
    cur = [doc]
    for p in parts:
        star = p.endswith("[*]")
        key = p[:-3] if star else p
        nxt = []
        saw = False
        for c in cur:
            if isinstance(c, dict) and key in c:
                saw = True
                v = c[key]
                if star and isinstance(v, list):
                    nxt.extend(v)
                else:
                    nxt.append(v)
        if not saw:
            return False, None, "MISSING"
        cur = nxt
        if not cur:
            return True, [], "EMPTY"
    return True, cur, "OK"

def filled(doc, jp, empty_is_skip=True, require_all=True):
    """判断所需字段是否已回填。
    - 路径不存在 -> 未回填
    - 空容器（空数组或空对象）-> 默认视为未回填；empty_is_skip=False 时视为无实例（空真通过）
    - 含 null -> require_all=True 时视为未回填；False 时只要有任一实例已填即视为已回填
    """
    ok, vals, st = dig(doc, jp)
    if not ok:
        return False, "路径不存在"
    if st == "EMPTY":
        if empty_is_skip:
            return False, "空容器（视为未回填）"
        return True, "空容器（无实例，按空真判定）"
    if all(isinstance(x, (list, dict)) and len(x) == 0 for x in vals):
        if empty_is_skip:
            return False, "空容器（视为未回填）"
        return True, "空容器（无实例，按空真判定）"
    if any(x is None for x in vals):
        if require_all:
            return False, "字段未回填"
        if all(x is None for x in vals):
            return False, "字段未回填"
        return True, "部分实例未填（按已填实例判定）"
    return True, "已回填"

def one(doc, jp, default=None):
    ok, vals, st = dig(doc, jp)
    if not ok or st == "EMPTY":
        return default
    v = vals[0]
    return default if v is None else v

# 字数口径（Q-04 定案）：汉字计 1 字，ASCII 字母计 0.5 字，其余字符不计
def text_len(s):
    total = 0.0
    for ch in s:
        if "\u4e00" <= ch <= "\u9fff":
            total += 1.0
        elif ch.isascii() and ch.isalpha():
            total += 0.5
    return total

def indent_issues(text):
    """CS-A01 缩进口径（2 空格）：
    1) 行首不得含 Tab；
    2) 顶层首个非空行顶格（缩进 0）；
    3) 块的首行（上一行以 { 或 [ 结尾）与闭合行（以 } 或 ] 开头）缩进 = 2×嵌套深度；
    4) 其余折行允许比 2×深度更深，但必须同奇偶（以 2 空格为步长）。"""
    issues = []
    depth = 0
    prev_open = False
    first = True
    for lineno, line in enumerate(text.split("\n"), 1):
        line = line.rstrip("\r")
        stripped = line.lstrip(" \t")
        if not stripped:
            continue
        lead = line[:len(line) - len(stripped)]
        clo = 0
        for ch in stripped:
            if ch in "}]":
                clo += 1
            else:
                break
        expect = 2 * max(depth - clo, 0)
        if "\t" in lead:
            issues.append((lineno, "行首缩进含 Tab（要求 2 空格缩进，禁 Tab）"))
        elif first and lead:
            issues.append((lineno, "首个非空行缩进 %d 空格，应为 0（顶层键顶格）" % len(lead)))
        elif clo > 0 or prev_open:
            if len(lead) != expect:
                issues.append((lineno, "行首缩进 %d 空格，应为 %d（2 空格缩进）" % (len(lead), expect)))
        elif len(lead) < expect or (len(lead) - expect) % 2:
            issues.append((lineno, "行首缩进 %d 空格，应 ≥%d 且以 2 空格为步长（2 空格缩进）" % (len(lead), expect)))
        first = False
        in_str = False
        esc = False
        for ch in stripped:
            if in_str:
                if esc:
                    esc = False
                elif ch == "\\":
                    esc = True
                elif ch == '"':
                    in_str = False
            else:
                if ch == '"':
                    in_str = True
                elif ch in "{[":
                    depth += 1
                elif ch in "}]":
                    depth -= 1
        tail = stripped.rstrip()
        prev_open = tail.endswith("{") or tail.endswith("[")
    return issues

# 阶段 C 门禁所需的生成产物摘要；未提供时为 None，对应门禁按“缺产物”记为 SKIP（数据缺失，不是恒 SKIP）
ARTIFACT = None

def main():
    ap = argparse.ArgumentParser(description="内容规格自动校验器")
    ap.add_argument("spec")
    ap.add_argument("--gates", default=None)
    ap.add_argument("--theme", default=None)
    ap.add_argument("--registries", default=None)
    ap.add_argument("--artifact", default=None,
                    help="生成产物摘要（阶段 C 门禁所需，schema=mapgen.generated/1.0）")
    ap.add_argument("--report", default=None)
    ap.add_argument("--quiet", action="store_true")
    a = ap.parse_args()

    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    gates_path = a.gates or os.path.join(here, "Samples", "content_spec_gates.json")
    try:
        gates = load(gates_path)
        spec = load(a.spec)
    except Exception as e:
        sys.stderr.write("参数或文件错误: %s\n" % e)
        return 1
    if isinstance(spec, dict):
        spec["_file"] = a.spec
    theme = load(a.theme) if a.theme else None
    regs = load(a.registries) if a.registries else {}
    global ARTIFACT
    try:
        ARTIFACT = load(a.artifact) if a.artifact else None
    except Exception as e:
        sys.stderr.write("产物摘要不可解析: %s\n" % e)
        return 1
    pm = gates.get("path_map", {})

    results = []
    for g in gates["gates"]:
        code = g["code"]
        missing = []
        for fld in g["required_fields"]:
            jp = pm.get(fld)
            if jp is None:
                missing.append(fld + "(无路径映射)")
                continue
            ok, why = filled(spec, jp, g.get("empty_is_skip", True), g.get("require_all_instances", True))
            if not ok:
                missing.append(fld + "(" + why + ")")
        if missing:
            results.append({"code": code, "name": g["name"], "phase": g["phase"],
                            "level": g["level"], "status": "SKIP",
                            "reason": "所需字段未就绪: " + ", ".join(missing), "issues": []})
            continue
        fn = CHECKS.get(code)
        if fn is None:
            issues = [{"message": "缺少门禁实现：门禁定义含 %s，但校验器 CHECKS 未注册该码，按阻断处理" % code,
                       "subject": code, "detail": {"gate": code}, "severity": "blocking"}]
        else:
            try:
                issues = fn(spec, theme, regs, g)
            except Exception as e:
                issues = [{"message": "门禁实现异常: %s" % e, "subject": code, "detail": {}}]
        if not issues:
            status = "PASS"
        elif all(i.get("severity") == "skip" for i in issues):
            status = "SKIP"
        elif any(i.get("severity", g["level"]) == "blocking" for i in issues):
            status = "FAIL"
        else:
            status = "WARN"
        reason = issues[0].get("message", "") if (status == "SKIP" and issues) else ""
        results.append({"code": code, "name": g["name"], "phase": g["phase"],
                        "level": g["level"], "status": status, "reason": reason, "issues": issues})

    blocking = [r for r in results if r["status"] == "FAIL"]
    warn = [r for r in results if r["status"] == "WARN"]
    skip = [r for r in results if r["status"] == "SKIP"]
    passn = [r for r in results if r["status"] == "PASS"]

    report = {"spec": os.path.basename(a.spec), "gates_total": len(results),
              "pass": len(passn), "warn": len(warn), "fail": len(blocking), "skip": len(skip),
              "by_phase": {}, "by_c_item": {}, "results": results}
    for r in results:
        report["by_phase"].setdefault(r["phase"], {"pass":0,"warn":0,"fail":0,"skip":0})[r["status"].lower()] += 1
    for g in gates["gates"]:
        for ci in g["c_items"]:
            report["by_c_item"].setdefault(ci, {"pass":0,"warn":0,"fail":0,"skip":0})
    for r in results:
        g = next(x for x in gates["gates"] if x["code"] == r["code"])
        for ci in g["c_items"]:
            report["by_c_item"][ci][r["status"].lower()] += 1

    if not a.quiet:
        print("内容规格校验: %s" % os.path.basename(a.spec))
        print("门禁 %d 条 | 通过 %d | 告警 %d | 阻断 %d | 跳过 %d"
              % (len(results), len(passn), len(warn), len(blocking), len(skip)))
        print("阶段: " + " | ".join("%s=%s" % (k, v) for k, v in sorted(report["by_phase"].items())))
        print("回填进度: 已启用 %d / %d 条门禁（SKIP %d 条即尚未回填）"
              % (len(results) - len(skip), len(results), len(skip)))
        for r in blocking + warn:
            print("[%s] %s %s" % (r["status"], r["code"], r["name"]))
            for i in r["issues"]:
                print("    - %s" % i.get("message", ""))
        if skip:
            print("跳过明细（未回填字段）:")
            for r in skip:
                print("    %s %s -> %s" % (r["code"], r["name"], r["reason"]))

    if a.report:
        with io.open(a.report, "w", encoding="utf-8", newline="\n") as f:
            f.write(json.dumps(report, ensure_ascii=False, indent=2) + "\n")
    return 2 if blocking else 0


# ---------------- 判定实现 ----------------

def _iss(msg, subject=None, **detail):
    d = {"message": msg, "subject": subject or "", "detail": detail}
    return d

def floors(spec):
    return spec.get("floors") or []

def main_floors(spec):
    return [f for f in floors(spec) if f.get("branch_id") == "main"]

def depth_order(spec):
    fs = main_floors(spec)
    return sorted(fs, key=lambda f: f.get("floor_index", 0))

def CHECKS():
    C = {}
    def reg(code, fn):
        C[code] = fn

    def a01(s,t,r,g):
        path = s.get("_file")
        if not path:
            return [{"message": "未注入 _file，无法校验原始文件格式（CS-A01）",
                     "subject": "", "detail": {}, "severity": "blocking"}]
        try:
            with open(path, "rb") as f:
                raw = f.read()
        except Exception as e:
            return [_iss("文件不可读: %s" % e)]
        out = []
        if raw.startswith(b"\xef\xbb\xbf"):
            out.append(_iss("文件以 UTF-8 BOM 开头（要求 UTF-8 无 BOM）"))
            raw = raw[3:]
        try:
            text = raw.decode("utf-8")
        except UnicodeDecodeError as e:
            return [_iss("文件不是合法 UTF-8: %s" % e)]
        try:
            json.loads(text)
        except Exception as e:
            out.append(_iss("JSON 不可解析: %s" % e))
            return out
        for lineno, msg in indent_issues(text):
            if len(out) >= 20:
                out.append(_iss("缩进问题过多，仅列前 20 条，完整清单请用独立格式化工具复查"))
                break
            out.append(_iss("第 %d 行%s" % (lineno, msg)))
        return out
    reg("CS-A01", a01)

    reg("CS-A02", lambda s,t,r,g: [] if s.get("schema")=="mapgen.content/1.0" else [_iss("schema 非 %s" % "mapgen.content/1.0", s.get("schema"))])
    def a03(s,t,r,g):
        if not t: return [{"message":"未提供主题库，跳过判定","subject":"","detail":{},"severity":"skip"}]
        key = str(s.get("theme_id"))+"@"+str(s.get("theme_version"))
        return [] if key in (t.get("themes") or {}) else [_iss("主题 %s 在主题库中不存在" % key)]
    reg("CS-A03", a03)
    def a04(s,t,r,g):
        tid = s.get("tower_id") or ""
        out=[]
        if not re.match(r"^T_[A-Za-z0-9]+_\d{2}$", tid): out.append(_iss("tower_id 不符合 T_<THEME>_<NN> 形式", tid))
        base = os.path.splitext(os.path.basename(str(s.get("_file", ""))))[0]
        if base and base != tid: out.append(_iss("tower_id 与文件名不一致", "%s vs %s" % (tid, base)))
        return out
    reg("CS-A04", a04)
    def a05(s,t,r,g):
        need=["tower_id","theme_id","theme_version","tower_seed","floor_count","floors"]
        return [_iss("必填字段 %s 为空" % k) for k in need if s.get(k) in (None,"",[])]
    reg("CS-A05", a05)
    def a06(s,t,r,g):
        n=len(floors(s)); b=len(s.get("branch_plan") or []); fc=s.get("floor_count")
        return [] if n==fc+b else [_iss("层数不一致: floors=%d, floor_count=%d, branch_plan=%d" % (n,fc,b))]
    reg("CS-A06", a06)
    def a07(s,t,r,g):
        return [_iss("layer_type 非法", f.get("layer_type")) for f in floors(s) if f.get("layer_type") not in LAYER_TYPES]
    reg("CS-A07", a07)
    def a08(s,t,r,g):
        return [_iss("layer_role 非法", f.get("layer_role")) for f in floors(s) if f.get("layer_role") not in LAYER_ROLES]
    reg("CS-A08", a08)
    def a09(s,t,r,g):
        roles=[f.get("layer_role") for f in floors(s)]; out=[]
        if roles.count("entry")!=1: out.append(_iss("入口层数量应为 1，实为 %d" % roles.count("entry")))
        if roles.count("boss")!=1: out.append(_iss("首领层数量应为 1，实为 %d" % roles.count("boss")))
        if roles.count("transition")<1: out.append(_iss("至少需要 1 个过渡层"))
        return out
    reg("CS-A09", a09)
    def a10(s,t,r,g):
        out=[]; bp=s.get("branch_plan") or []
        ids=[b.get("branch_id") for b in bp]
        if len(ids)!=len(set(ids)): out.append(_iss("branch_id 重复"))
        mains={f.get("floor_index") for f in main_floors(s)}
        for b in bp:
            if b.get("parent_floor") not in mains: out.append(_iss("支线 %s 的 parent_floor %s 不存在" % (b.get("branch_id"), b.get("parent_floor"))))
            hit=[f for f in floors(s) if f.get("branch_id")==b.get("branch_id")]
            if len(hit)!=1: out.append(_iss("支线 %s 在 floors 中应恰有 1 层，实为 %d" % (b.get("branch_id"), len(hit))))
        return out
    reg("CS-A10", a10)
    def a11(s,t,r,g):
        if not t: return [{"message":"未提供主题库，跳过判定","subject":"","detail":{},"severity":"skip"}]
        allowed=set(((t.get("themes") or {}).get(str(s.get("theme_id"))+"@"+str(s.get("theme_version"))) or {}).get("morpheme_weights") or {})
        if not allowed: return [{"message":"主题未声明 morpheme_weights，跳过判定","subject":"","detail":{},"severity":"skip"}]
        out=[]
        for f in floors(s):
            for m in (f.get("_effective_morpheme_plan") or {}):
                if m not in allowed: out.append(_iss("层 F%s 用了不在主题允许族内的语素 %s" % (f.get("floor_index"), m), f.get("branch_id")))
        return out
    reg("CS-A11", a11)
    def a12(s,t,r,g):
        out=[]
        for f in floors(s):
            for a_ in (f.get("assertions") or []):
                if a_.get("kind") not in ASSERTION_KINDS: out.append(_iss("断言 kind 非法", a_.get("kind")))
        return out
    reg("CS-A12", a12)
    def a13(s,t,r,g):
        out=[]
        for f in floors(s):
            p=f.get("poi_profile") or {}
            if p.get("bias") and p["bias"] not in POI_TYPES: out.append(_iss("POI bias 非法", p.get("bias")))
            for x in (p.get("forced") or []):
                if x.get("type") not in POI_TYPES: out.append(_iss("强制 POI 类型非法", x.get("type")))
        return out
    reg("CS-A13", a13)
    def a14(s,t,r,g):
        out=[]
        for f in floors(s):
            v=(f.get("monster_profile") or {}).get("coverage_radius_m")
            if v is not None and not (0 < v <= 12): out.append(_iss("coverage_radius_m 越界", v))
        return out
    reg("CS-A14", a14)
    def a15(s,t,r,g):
        out=[]
        mains={f.get("floor_index"): f for f in main_floors(s)}
        pmap={b.get("branch_id"): b.get("parent_floor") for b in (s.get("branch_plan") or [])}
        for f in floors(s):
            if f.get("branch_id")=="main": continue
            co=(f.get("monster_profile") or {}).get("count_override")
            if not co: continue
            pid=pmap.get(f.get("branch_id"), f.get("floor_index"))
            parent=mains.get(pid)
            if not parent: continue
            pcalc=(parent.get("monster_profile") or {}).get("density_base",0)*parent.get("area_m2",0)/100.0
            if pcalc>0 and co > pcalc*0.5: out.append(_iss("支线层怪数 %s 超过父层推算值 %.1f 的一半" % (co, pcalc), f.get("branch_id")))
        return out
    reg("CS-A15", a15)
    def a16(s,t,r,g):
        idx=r.get("case_index")
        if not idx: return [{"message":"未提供用例索引（--registries case_index），跳过判定","subject":"","detail":{},"severity":"skip"}]
        out=[]
        for f in floors(s):
            for a_ in (f.get("assertions") or []):
                if a_.get("kind") not in idx: out.append(_iss("断言 %s 找不到对应用例" % a_.get("kind")))
        return out
    reg("CS-A16", a16)
    def a17(s,t,r,g):
        out=[]
        seen=set()
        for f in floors(s):
            fi=f.get("floor_index"); bid=f.get("branch_id")
            if isinstance(fi,bool) or not isinstance(fi,int) or fi<1:
                out.append(_iss("floor_index 应为 >=1 的整数", "%s/%s" % (bid, fi)))
                continue
            if (fi,bid) in seen: out.append(_iss("层号 (%s, %s) 重复，会导致派生层种子相同" % (fi,bid), bid))
            seen.add((fi,bid))
        fc=s.get("floor_count")
        if isinstance(fc,int) and not isinstance(fc,bool):
            got=sorted(f.get("floor_index") for f in main_floors(s)
                       if isinstance(f.get("floor_index"),int) and not isinstance(f.get("floor_index"),bool))
            if got!=list(range(1,fc+1)):
                out.append(_iss("主线层号应为 1~%d 的连续集合，实际 %s" % (fc, got), "main"))
        pmap={b.get("branch_id"): b.get("parent_floor") for b in (s.get("branch_plan") or [])}
        for f in floors(s):
            bid=f.get("branch_id")
            if bid=="main" or bid not in pmap: continue
            if f.get("floor_index")!=pmap[bid]:
                out.append(_iss("支线层 %s 的 floor_index 应等于父层 %s" % (bid, pmap[bid]), bid))
        return out
    reg("CS-A17", a17)

    def b01(s,t,r,g):
        n = s.get("display_name") or ""
        out = []
        if not n.strip():
            return [_iss("塔名为空")]
        if text_len(n) > 12:
            out.append(_iss("塔名超过 12 字"))
        residue = n
        for w in BAN_WORDS:
            residue = residue.replace(w, "")
        if not residue.strip():
            out.append(_iss("塔名只有类型词，缺少实义词", n))
        return out
    reg("CS-B01", b01)
    reg("CS-B02", lambda s,t,r,g: ([] if s.get("epithet") is None or text_len(s["epithet"])<=16 else [_iss("副标题超过 16 字")]))
    reg("CS-B03", lambda s,t,r,g: ([] if text_len(s.get("narrative",{}).get("one_line") or "")<=40 else [_iss("定位句超过 40 字")]))
    reg("CS-B04", lambda s,t,r,g: ([] if s.get("difficulty_band") in ("early","mid","late","endgame") else [_iss("difficulty_band 非法", s.get("difficulty_band"))]))
    def b05(s,t,r,g):
        out=[]
        for k in ("power_index","monster_scale","reward_scale"):
            v=s.get(k)
            if v is not None and not (0.5<=v<=2.0): out.append(_iss("%s 越界 [0.5,2.0]" % k, v))
        return out
    reg("CS-B05", b05)
    def b06(s,t,r,g):
        p=s.get("power_index") or 0; rw=s.get("reward_scale") or 0
        return [_iss("power_index 与 reward_scale 同时 > 1.5（既最难又最赚）")] if (p>1.5 and rw>1.5) else []
    reg("CS-B06", b06)
    def b07(s,t,r,g):
        peers=r.get("towers_by_region",{}).get(str((s.get("world_anchor") or {}).get("region_id")))
        if not peers: return [{"message":"未提供同区域塔索引，跳过判定","subject":"","detail":{},"severity":"skip"}]
        bands={p.get("difficulty_band") for p in peers if p.get("difficulty_band")}
        return [] if len(bands)>=2 else [_iss("同区域 %d 座塔只有 1 个难度带" % len(peers))]
    reg("CS-B07", b07)
    def b08(s,t,r,g):
        reg_=r.get("tier_registry")
        if not reg_: return [{"message":"未提供怪物 tier 名册（Q-01），跳过判定","subject":"","detail":{},"severity":"skip"}]
        out=[]
        for f in floors(s):
            for m in (f.get("monster_profile") or {}).get("pool") or []:
                if m not in reg_: out.append(_iss("怪物 %s 在 tier 名册中无定义" % m, f.get("branch_id")))
        return out
    reg("CS-B08", b08)
    def b09(s,t,r,g):
        reg_=r.get("tier_registry")
        if not reg_: return [{"message":"未提供怪物 tier 名册（Q-01），跳过判定","subject":"","detail":{},"severity":"skip"}]
        out=[]
        for f in floors(s):
            mp=f.get("monster_profile") or {}
            band=mp.get("tier_band"); tier=mp.get("strength_tier")
            if not band: continue
            lo,hi=(band.split("~")+[band])[:2] if "~" in band else (band,band)
            for m in mp.get("pool") or []:
                mt=reg_.get(m)
                if mt is None: continue
                if not (lo<=mt<=hi): out.append(_iss("层 F%s 的怪 %s(tier %s) 超出强度带 %s" % (f.get("floor_index"),m,mt,band), f.get("branch_id")))
        return out
    reg("CS-B09", b09)
    def b10(s,t,r,g):
        prev=None; out=[]
        for f in depth_order(s):
            band=(f.get("monster_profile") or {}).get("tier_band")
            if not band: continue
            hi=band.split("~")[-1]
            if prev and hi<prev: out.append(_iss("层 F%s 强度带上界 %s 低于上层 %s" % (f.get("floor_index"),hi,prev), f.get("branch_id")))
            prev=hi
        return out
    reg("CS-B10", b10)
    def b11(s,t,r,g):
        if not t: return [{"message":"未提供主题库，跳过判定","subject":"","detail":{},"severity":"skip"}]
        th=(t.get("themes") or {}).get(str(s.get("theme_id"))+"@"+str(s.get("theme_version"))) or {}
        bottom=th.get("bottom_monster")
        if not bottom: return [{"message":"主题未声明 bottom_monster，跳过判定","subject":"","detail":{},"severity":"skip"}]
        out=[]
        for f in floors(s):
            if bottom not in ((f.get("monster_profile") or {}).get("pool") or []): out.append(_iss("层 F%s 的池缺少底层怪 %s" % (f.get("floor_index"), bottom), f.get("branch_id")))
        return out
    reg("CS-B11", b11)
    def b12(s,t,r,g):
        out=[]
        for f in floors(s):
            v=(f.get("monster_profile") or {}).get("elite_ratio")
            if v is not None and not (0<=v<=0.20): out.append(_iss("elite_ratio 越界 [0,0.20]", v))
        return out
    reg("CS-B12", b12)
    def b13(s,t,r,g):
        out=[]
        for f in floors(s):
            mp=f.get("monster_profile") or {}
            v=mp.get("elite_ratio")
            if v and not (mp.get("elite_rule") or "").strip(): out.append(_iss("elite_ratio>0 但 elite_rule 为空", f.get("branch_id")))
        return out
    reg("CS-B13", b13)
    def c01(s,t,r,g):
        if not ARTIFACT:
            return [{"message":"未提供 --artifact（阶段 C 需生成产物摘要），本条记 SKIP 而非通过",
                     "subject":"","detail":{},"severity":"skip"}]
        spec_idx = {}
        for f in floors(s):
            spec_idx[(f.get("floor_index"), f.get("branch_id"))] = f
        art_idx = {}
        out = []
        for fl in (ARTIFACT.get("floors") or []):
            key = (fl.get("floor_index"), fl.get("branch_id"))
            art_idx[key] = fl
            sf = spec_idx.get(key)
            if sf is None:
                out.append(_iss("产物含内容规格未声明的层 F%s/%s" % (key[0], key[1]), str(key[1])))
                continue
            decl = (sf.get("monster_profile") or {}).get("elite_ratio")
            total = fl.get("monster_total"); elite = fl.get("elite_total")
            if decl is None or total in (None, 0) or elite is None:
                out.append(_iss("层 F%s/%s 产物缺少 monster_total / elite_total，无法核对精英比例" % (key[0], key[1]), str(key[1])))
                continue
            actual = float(elite) / float(total)
            if decl == 0:
                if elite != 0:
                    out.append(_iss("层 F%s/%s 声明精英比例 0，产物实际 %d/%d" % (key[0], key[1], elite, total), str(key[1])))
            else:
                dev = abs(actual - decl) / float(decl)
                if dev > 0.15:
                    out.append(_iss("层 F%s/%s 实际精英比例 %.3f 与声明 %.3f 偏差 %.1f%% > 15%%"
                                    % (key[0], key[1], actual, decl, dev * 100), str(key[1])))
        for key in spec_idx:
            if key not in art_idx:
                out.append(_iss("产物缺少层 F%s/%s 的生成记录" % (key[0], key[1]), str(key[1])))
        return out
    reg("CS-C01", c01)
    def b14(s,t,r,g):
        c=(s.get("reward_curve") or {}).get("curve") or {}
        k=c.get("kind")
        if k not in ("linear","smoothstep","stepped","custom"): return [_iss("curve.kind 非法", k)]
        if k in ("linear","smoothstep") and not ("start" in c and "end" in c): return [_iss("curve 缺少 start/end")]
        if k=="stepped" and not c.get("steps"): return [_iss("curve 缺少 steps")]
        if k=="custom" and not c.get("points"): return [_iss("curve 缺少 points")]
        return []
    reg("CS-B14", b14)
    def b15(s,t,r,g):
        out=[]; prev=None
        for f in depth_order(s):
            b=(f.get("reward_profile") or {}).get("budget")
            if b is None: continue
            if prev is not None and b<prev: out.append(_iss("层 F%s 的 budget %s 低于上层 %s" % (f.get("floor_index"),b,prev), f.get("branch_id")))
            prev=b
        return out
    reg("CS-B15", b15)
    def b16(s,t,r,g):
        c=(s.get("reward_curve") or {}).get("curve") or {}
        base=(s.get("reward_curve") or {}).get("base_value")
        if base is None or not c: return [{"message":"缺少 base_value 或 curve，跳过判定","subject":"","detail":{},"severity":"skip"}]
        fs=depth_order(s); n=len(fs)
        out=[]
        if n<2: return out
        st=c.get("start",1.0); en=c.get("end",2.0)
        for i,f in enumerate(fs):
            b=(f.get("reward_profile") or {}).get("budget")
            if b is None: continue
            frac=i/float(n-1)
            exp=base*(st+(en-st)*frac)
            if exp>0 and abs(b-exp)/exp>0.20: out.append(_iss("层 F%s 的 budget %s 与曲线期望 %.1f 偏差 >20%%" % (f.get("floor_index"),b,exp), f.get("branch_id")))
        return out
    reg("CS-B16", b16)
    def b17(s,t,r,g):
        out=[]
        for f in floors(s):
            rp=f.get("reward_profile") or {}
            if rp.get("kind") not in (None,"none") and not (rp.get("budget") or 0)>0: out.append(_iss("kind=%s 但 budget 非正" % rp.get("kind"), f.get("branch_id")))
        return out
    reg("CS-B17", b17)
    def b18(s,t,r,g):
        out=[]; prev=None
        for f in depth_order(s):
            b=(f.get("reward_profile") or {}).get("budget")
            d=(f.get("monster_profile") or {}).get("density_base")
            if b is None or d is None: continue
            if prev and b<prev[0] and d>=prev[1]: out.append(_iss("层 F%s 更难但奖励更低" % f.get("floor_index"), f.get("branch_id")))
            prev=(b,d)
        return out
    reg("CS-B18", b18)
    def b19(s,t,r,g):
        names=r.get("reward_tier_registry")
        if not names: return [{"message":"未提供奖励档位名册（Q-02），跳过判定","subject":"","detail":{},"severity":"skip"}]
        out=[]
        for f in floors(s):
            tp=(f.get("reward_profile") or {}).get("tier")
            if tp and tp not in names: out.append(_iss("奖励档 %s 不在名册内" % tp, f.get("branch_id")))
        return out
    reg("CS-B19", b19)
    def b20(s,t,r,g):
        out=[]
        for f in floors(s):
            if f.get("layer_role")!="service": continue
            rp=f.get("reward_profile") or {}
            if not (rp.get("price_band") or 0)>0: out.append(_iss("服务层缺少正 price_band", f.get("branch_id")))
            if not (rp.get("stock_count") or 0)>=1: out.append(_iss("服务层 stock_count 应 >= 1", f.get("branch_id")))
            if not isinstance(rp.get("restock"), bool): out.append(_iss("服务层 restock 应为 bool", f.get("branch_id")))
        return out
    reg("CS-B20", b20)
    def b21(s,t,r,g):
        svc=sorted([f for f in floors(s) if f.get("layer_role")=="service"], key=lambda f: f.get("floor_index",0))
        out=[]; prev=None
        for f in svc:
            pb=(f.get("reward_profile") or {}).get("price_band")
            if pb is None: continue
            if prev is not None and pb<prev: out.append(_iss("深层商店价格带 %s 低于浅层 %s" % (pb,prev), f.get("branch_id")))
            prev=pb
        return out
    reg("CS-B21", b21)
    def b22(s,t,r,g):
        out=[]
        for f in floors(s):
            if f.get("layer_type")!="boss": continue
            bd=(f.get("reward_profile") or {}).get("boss_drop")
            if not bd: out.append(_iss("首领层 boss_drop 为空", f.get("branch_id")))
        return out
    reg("CS-B22", b22)
    def b23(s,t,r,g):
        out=[]
        for f in floors(s):
            pc=(f.get("reward_profile") or {}).get("pity_count")
            if pc is None: continue
            if not (isinstance(pc,int) and pc>=1): out.append(_iss("pity_count 应为 >=1 的整数", pc))
        return out
    reg("CS-B23", b23)
    def b24(s,t,r,g):
        names=r.get("pool_registry")
        if not names: return [{"message":"未提供掉落池名册（Q-02），跳过判定","subject":"","detail":{},"severity":"skip"}]
        out=[]
        for tg in (s.get("pool_tags") or []):
            if tg not in names: out.append(_iss("掉落池标签 %s 不在名册内" % tg))
        return out
    reg("CS-B24", b24)
    def b25(s,t,r,g):
        names=[(f.get("narrative") or {}).get("display_name") for f in floors(s)]
        names=[n for n in names if n]
        dup=[n for n in set(names) if names.count(n)>1]
        return [_iss("层名重复", d) for d in dup]
    reg("CS-B25", b25)
    def b26(s,t,r,g):
        out=[]
        for f in floors(s):
            n=(f.get("narrative") or {}).get("display_name") or ""
            if text_len(n)>8: out.append(_iss("层名超过 8 字", n))
        return out
    reg("CS-B26", b26)
    def b27(s,t,r,g):
        out=[]
        for f in floors(s):
            n=(f.get("narrative") or {}).get("display_name") or ""
            if SEQ_RE.search(n): out.append(_iss("层名不得含层号", n))
        return out
    reg("CS-B27", b27)
    def b28(s,t,r,g):
        out=[]
        for f in floors(s):
            n=(f.get("narrative") or {}).get("display_name") or ""
            for w in SPOIL_WORDS:
                if w in n: out.append(_iss("层名剧透: %s" % w, n))
        return out
    reg("CS-B28", b28)
    def b29(s,t,r,g):
        out=[]
        for f in floors(s):
            e=(f.get("narrative") or {}).get("epigraph")
            if e and text_len(e)>24: out.append(_iss("铭文超过 24 字", f.get("branch_id")))
        return out
    reg("CS-B29", b29)
    def b30(s,t,r,g):
        tb=(s.get("narrative") or {}).get("taboos") or []
        return [] if len(tb)>=1 else [_iss("塔级禁忌至少 1 条")]
    reg("CS-B30", b30)
    def b31(s,t,r,g):
        out=[]
        for x in ((s.get("narrative") or {}).get("taboos") or []):
            if len(x.strip())<2: out.append(_iss("禁忌条目过短", x))
            if NEG_RE.search(x): out.append(_iss("禁忌应写正向元素，不含否定词", x))
        return out
    reg("CS-B31", b31)
    def b32(s,t,r,g):
        return [_iss("层 F%s 缺装饰母题" % f.get("floor_index"), f.get("branch_id")) for f in floors(s) if not (f.get("narrative") or {}).get("motif")]
    reg("CS-B32", b32)
    def c02(s,t,r,g):
        if not ARTIFACT:
            return [{"message":"未提供 --artifact（阶段 C 需生成产物摘要），本条记 SKIP 而非通过",
                     "subject":"","detail":{},"severity":"skip"}]
        taboos = (s.get("narrative") or {}).get("taboos") or []
        audit = ARTIFACT.get("taboo_audit")
        if not isinstance(audit, list):
            return [_iss("产物缺少 taboo_audit 清单，无法完成禁忌核对")]
        by = {}
        for a in audit:
            if isinstance(a, dict) and a.get("taboo") is not None:
                by[a.get("taboo")] = a
        out = []
        for tb in taboos:
            a = by.get(tb)
            if a is None:
                out.append(_iss("产物未提供禁忌「%s」的核对记录" % tb))
                continue
            if a.get("checked") is not True:
                out.append(_iss("禁忌「%s」标记为未核对" % tb))
            for v in (a.get("violations") or []):
                out.append(_iss("产物违反禁忌「%s」：%s" % (tb, v)))
        for k in by:
            if k not in taboos:
                out.append(_iss("产物核对了内容规格未声明的禁忌「%s」" % k))
        return out
    reg("CS-C02", c02)
    def b33(s,t,r,g):
        out=[]
        for f in floors(s):
            c=(f.get("poi_profile") or {}).get("count") or [0,0]
            if len(c)!=2 or c[0]>c[1] or c[0]<0: out.append(_iss("POI 数量区间非法", c))
        return out
    reg("CS-B33", b33)
    def b34(s,t,r,g):
        m=s.get("poi_drop_map") or {}; out=[]
        for f in floors(s):
            for x in ((f.get("poi_profile") or {}).get("forced") or []):
                if x.get("type") not in m: out.append(_iss("强制 POI %s 在 poi_drop_map 中无对应" % x.get("type"), f.get("branch_id")))
        return out
    reg("CS-B34", b34)
    def b35(s,t,r,g):
        out=[]
        for k,v in (s.get("poi_drop_map") or {}).items():
            if not v: out.append(_iss("POI %s 的掉落物为空" % k))
        return out
    reg("CS-B35", b35)
    def b36(s,t,r,g):
        vals=[json.dumps(v,sort_keys=True,ensure_ascii=False) for v in (s.get("poi_drop_map") or {}).values()]
        return [_iss("不同 POI 的掉落物完全相同")] if len(vals)>1 and len(set(vals))<len(vals) else []
    reg("CS-B36", b36)
    def b37(s,t,r,g):
        m=s.get("poi_drop_map") or {}; out=[]
        for f in floors(s):
            for a_ in (f.get("assertions") or []):
                if a_.get("kind")=="poi_present" and a_.get("type") not in m: out.append(_iss("断言 poi_present %s 无法解析到掉落物" % a_.get("type"), f.get("branch_id")))
        return out
    reg("CS-B37", b37)
    return C

CHECKS = CHECKS()

if __name__ == "__main__":
    sys.exit(main())
