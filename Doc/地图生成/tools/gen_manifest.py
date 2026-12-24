#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""manifest 派生字段生成器：按《实现文档》§2.3 的公式重算 floor_seed。

公式（与《接口文档》§3.1、《实现文档》§2.3 一致）：

    floor_seed = SplitMix64(FNV1a64(str(tower_seed) + "#floor#" + str(floor_index) + "#" + branch_id))

约束：
- 只用标准库，确定性；不读时间、系统随机或进程状态。
- SplitMix64 的输出按无符号 64 位解释（与《索引与校验执行记录》§4.4 的实算值一致）。
- 只改 manifest 中的 floor_seed，其它字段与文件排版保持原样；open_world 无 floors 时为 no-op。

用法：
    python3 Doc/地图生成/tools/gen_manifest.py <manifest.json> [...]
    python3 Doc/地图生成/tools/gen_manifest.py <manifest.json> --check
"""

from __future__ import annotations

import json
import os
import re
import sys
import tempfile
from typing import Any

MASK64 = (1 << 64) - 1
FNV_OFFSET_BASIS = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
SPLITMIX_GAMMA = 0x9E3779B97F4A7C15
SPLITMIX_MUL1 = 0xBF58476D1CE4E5B9
SPLITMIX_MUL2 = 0x94D049BB133111EB

FLOOR_SEED_RE = re.compile(r'("floor_seed"\s*:\s*)(-?\d+)')


class ManifestError(Exception):
    pass


def fnv1a64(text: str) -> int:
    """FNV-1a 64 位；输入按 UTF-8 编码。"""
    value = FNV_OFFSET_BASIS
    for byte in text.encode("utf-8"):
        value ^= byte
        value = (value * FNV_PRIME) & MASK64
    return value


def splitmix64(value: int) -> int:
    """SplitMix64 混合函数，输出无符号 64 位。"""
    value = (value + SPLITMIX_GAMMA) & MASK64
    mixed = value
    mixed = ((mixed ^ (mixed >> 30)) * SPLITMIX_MUL1) & MASK64
    mixed = ((mixed ^ (mixed >> 27)) * SPLITMIX_MUL2) & MASK64
    return (mixed ^ (mixed >> 31)) & MASK64


def derive_floor_seed(tower_seed: int, floor_index: int, branch_id: str) -> int:
    label = f"{tower_seed}#floor#{floor_index}#{branch_id}"
    return splitmix64(fnv1a64(label))


def _floor_specs(doc: dict[str, Any]) -> list[tuple[int, str, int]]:
    floors = doc.get("floors") or []
    if not floors:
        return []

    tower = doc.get("tower")
    if not isinstance(tower, dict) or "tower_seed" not in tower:
        raise ManifestError("manifest 含 floors 但缺少 tower.tower_seed")

    tower_seed = tower["tower_seed"]
    if not isinstance(tower_seed, int):
        raise ManifestError("tower.tower_seed 必须是整数")

    specs: list[tuple[int, str, int]] = []
    for index, floor in enumerate(floors):
        floor_index = floor.get("floor_index")
        branch_id = floor.get("branch_id")
        if not isinstance(floor_index, int) or not isinstance(branch_id, str):
            raise ManifestError(f"floors[{index}] 缺少数值型 floor_index 或字符串 branch_id")
        specs.append((floor_index, branch_id, derive_floor_seed(tower_seed, floor_index, branch_id)))
    return specs


def _write_atomic(path: str, text: str) -> None:
    directory = os.path.dirname(os.path.abspath(path)) or "."
    fd, tmp_path = tempfile.mkstemp(prefix=".gen_manifest.", dir=directory)
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="") as handle:
            handle.write(text)
        os.replace(tmp_path, path)
    except BaseException:
        if os.path.exists(tmp_path):
            os.unlink(tmp_path)
        raise


def regenerate(path: str, *, check: bool = False) -> bool:
    with open(path, "r", encoding="utf-8") as handle:
        text = handle.read()
    doc = json.loads(text)
    specs = _floor_specs(doc)

    if not specs:
        print(f"{path}: 无 floors，跳过（open_world 不派生 floor_seed）")
        return True

    matches = list(FLOOR_SEED_RE.finditer(text))
    if len(matches) != len(specs):
        raise ManifestError(
            f"{path}: floor_seed 字段数 {len(matches)} 与 floors 数 {len(specs)} 不一致，拒绝逐项改写"
        )

    changes: list[str] = []
    pieces: list[str] = []
    cursor = 0
    for match, (floor_index, branch_id, expected) in zip(matches, specs):
        actual = int(match.group(2))
        if actual != expected:
            changes.append(f"  ({floor_index}, {branch_id}): {actual} -> {expected}")
        pieces.append(text[cursor:match.start(2)])
        pieces.append(str(expected))
        cursor = match.end(2)
    pieces.append(text[cursor:])
    new_text = "".join(pieces)

    if changes:
        print(f"{path}: 重算 {len(changes)} 个 floor_seed")
        for line in changes:
            print(line)
    else:
        print(f"{path}: floor_seed 已与公式一致")

    if check:
        if changes:
            print(f"{path}: --check 失败（存在不一致）")
            return False
        return True

    if new_text != text:
        _write_atomic(path, new_text)
        print(f"{path}: 已写回")
    return True


def main(argv: list[str]) -> int:
    check = "--check" in argv
    paths = [arg for arg in argv if arg != "--check"]
    if not paths:
        print("用法: gen_manifest.py <manifest.json> [...] [--check]", file=sys.stderr)
        return 2

    ok = True
    for path in paths:
        try:
            ok = regenerate(path, check=check) and ok
        except (OSError, ValueError, ManifestError) as exc:
            print(f"{path}: {exc}", file=sys.stderr)
            ok = False
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
